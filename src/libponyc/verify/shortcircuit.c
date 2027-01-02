#include "shortcircuit.h"
#include "consumed_field.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/stringtab.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../expr/lambda.h"
#include "../expr/match.h"
#include "../expr/operator.h"
#include "../pass/expr.h"
#include "../pass/refer.h"
#include "../pass/sugar.h"
#include "../pass/traits.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// The consume record of a consumed key or of a consumed `this`. A key or
// `this` that isn't consumed has the empty record (all fields zero).
typedef struct sc_consume_t
{
  // A consume that reaches this point: the TK_CONSUME, or the reference for a
  // return-position auto-consume.
  ast_t* at;
  // The loop depth of the deepest loop part (condition or body) that a
  // reaching consume happened in and that the path hasn't left since (a path
  // that leaves a part moves the record out to the part it goes to), or 0.
  size_t part;
  // The loop depths of the parts that hold a reaching consume that no
  // loop-exit check has reported yet: bit d for depth d (sc_depth_bit). A path
  // that leaves a part at an exit that checks the loop rule reports the
  // consumes in the part, so it clears their bits. A path that leaves a part
  // at an exit that doesn't check the rule, such as an error, moves their
  // bits to the part it goes to, or clears them when that part declares the
  // key. The exits of a part report only a consume whose bit is in the part
  // or deeper, so that a consume that an exit of a loop inside the part
  // reported on every path isn't reported again. No bit is for a depth deeper
  // than `part`.
  //
  // Bit d is set only if the key isn't declared within the scope of the loop
  // part being walked at depth d (sc_is_part_local), the only part whose exits
  // can report it at that depth. Otherwise two records that differ only in a
  // bit that no exit can report would walk the same but compare unequal
  // (sc_state_equal), and sc_walk_loop_backedge would walk a loop's condition
  // again for them.
  uint64_t unreported;
} sc_consume_t;

// What a variable, a field or `this` can be on the paths that reach a point.
// SC_UNDEFINED and SC_CONSUMED are bits, so that status_meet keeps what either
// side has.
typedef enum
{
  // It has a value on every path.
  SC_DEFINED = 0,
  // It has never had a value on some path.
  SC_UNDEFINED = 1,
  // It is consumed on some path.
  SC_CONSUMED = 2,
  SC_UNDEFINED_CONSUMED = SC_UNDEFINED | SC_CONSUMED
} sc_status_t;

// What the code being tracked (sc_walk_tracked) did to a key or to `this` on
// the paths that reach a point. On a path that does nothing to it, the key
// keeps the status and the records it had where that code starts. Outside
// tracked code, that is the start of the whole walk.
//
// What code does to a key must not depend on the status of another key, and
// neither must which exits the code takes. One walk starts from the join of
// several paths, and sc_state_apply works out where each of them ends from the
// effect on each key alone. A rule that sets or consumes one key because of
// another would give a path the result of a path that it was joined with.
//
// The walker itself must not skip code because of a joined status. A key that
// one path starts with consumed is consumed in every joined state until the
// code sets it, whatever the code does on the other paths. To find out whether
// an earlier walk was enough, compare effects (sc_walk_covers).
typedef struct sc_effect_t
{
  // The status bits that a path can keep from the start.
  sc_status_t kept;
  // The status bits, the consume and the first assignment that the code gives
  // the key. A key that had an assignment at the start keeps it.
  sc_status_t made;
  sc_consume_t consume;
  ast_t* assigned_at;
  // Whether the key is consumed in every state that the code starts with
  // (sc_start_t). What the code does never changes this.
  bool start_consumed;
} sc_effect_t;

typedef struct sc_entry_t
{
  // Declaration node for local/param/capture, or NULL for a this-rooted field.
  ast_t* def;
  // NULL for a direct local/param/capture, or an interned field path.
  const char* path;
  sc_status_t status;
  // The first assignment to this key on some path that reaches this point, or
  // NULL. Set only for let and embed fields of this in a constructor.
  ast_t* assigned_at;
  sc_consume_t consume;
  sc_effect_t effect;
} sc_entry_t;

typedef struct sc_state_t
{
  // Kept sorted by (def, path) so lookup is O(log V) and meet is O(V).
  sc_entry_t* entries;
  size_t count;
  size_t cap;
  sc_status_t this_status;
  sc_consume_t this_consume;
  sc_effect_t this_effect;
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

// A return, with a record of the statuses of the fields of `this` on its path
// in a constructor. In a function or a behaviour the record is empty.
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

// A break or continue that leaves the body or `else` clause of a `try`, or the
// body of a `with`, and the state it leaves with. A jump whose state holds a
// consume that the loop rule of the part it leaves checks
// (sc_part_checks_entry) keeps its own state on its way to its loop, so that an
// error is reported at the jump itself. The other jumps of each kind share one
// entry, whose site is the first of them.
typedef struct sc_jump_t
{
  ast_t* site;
  // Whether other jumps of the same kind join this entry.
  bool shared;
  bool is_continue;
  bool has_value;
  sc_state_t state;
} sc_jump_t;

typedef struct sc_exit_states_t
{
  sc_state_t error_state;
  sc_state_t cleanup_error_state;
  sc_state_t cleanup_explicit_error_state;
  sc_state_t return_state;
  // The joined states of the breaks and continues that reach a loop frame.
  sc_state_t break_value_state;
  sc_state_t break_novalue_state;
  sc_state_t continue_state;
  // The breaks and continues that reach a `try` or `with` frame.
  sc_jump_t* jumps;
  size_t jump_count;
  size_t jump_cap;
  // Uninitialized TK_WHILE-owned TK_VAR nodes reached by live value breaks
  // after declaration (`seen`) and any left undefined at such a break
  // (`undef`). Dead exits leave these empty.
  sc_ast_set_t while_break_seen;
  sc_ast_set_t while_break_undef;
} sc_exit_states_t;

typedef enum sc_exit_kind_t
{
  SC_EXIT_ERROR,
  SC_EXIT_RETURN,
  SC_EXIT_JUMP
} sc_exit_kind_t;

// An exit of `kind` at `site` and a key (def, path).
typedef struct sc_key_report_t
{
  ast_t* site;
  sc_exit_kind_t kind;
  // The scope of the loop part that a loop exit leaves, or NULL.
  ast_t* part_scope;
  ast_t* def;
  const char* path;
} sc_key_report_t;

typedef struct sc_key_reports_t
{
  sc_key_report_t* items;
  size_t count;
  size_t cap;
} sc_key_reports_t;

typedef struct sc_frame_t
{
  sc_frame_kind_t kind;
  ast_t* ast;
  // For SC_FRAME_VAR_SCOPE, optional subtree filter (e.g., a method body)
  // restricting which declarations owned by `ast` this frame tracks.
  ast_t* var_within;
  // For SC_FRAME_LOOP, the scope of the loop part being walked: a local
  // declared within it doesn't have to be reassigned before the part ends.
  ast_t* part_scope;
  size_t loop_depth;
  bool in_body;
  // The live returns that leave this frame.
  sc_return_sites_t returns;
  // For a `try` or a `with`: each live error or return that reaches the
  // frame's cleanup with a key consumed that an assignment outside the frame
  // owns, and that key. If an exit of that kind then leaves the assignment with
  // the key consumed, the compile error is at the frame's node, and Info lines
  // show these exits (sc_add_exit_infos). When the `then` clause of an inner
  // `try` consumes the key, the returns that pass the clause are recorded here
  // for it. The errors that pass it aren't, because a frame keeps only the
  // joined state of its errors and not their sites. The compile error has no
  // Info line for such an error.
  sc_key_reports_t consumed_exits;
  // Uninitialized TK_VAR nodes owned by `ast` left undefined on any live
  // explicit jumping path leaving this scope after their declaration.
  sc_ast_set_t leaving_undef;
  sc_exit_states_t live;
  // Error, return and loop-jump states of paths that come from a clause that
  // can't run, inside this frame.
  sc_exit_states_t dead;
} sc_frame_t;

// A field path that the method consumes, with what the walk has learned about
// the methods it calls while the field is consumed (consumed_field.h).
typedef struct sc_consumed_field_t
{
  ast_t* def;
  const char* path;
  consumed_field_t* field;
} sc_consumed_field_t;

// A key that a consume in an owner's assignment consumes (sc_owner_t).
typedef struct sc_owned_t
{
  ast_t* def;
  const char* path;
  // NULL for a direct earlier field or capture of an object literal or a lambda
  // that is still being built. No object holds it yet, so code can't reach it
  // another way, and a jump can leave it consumed (sc_blocked_exit_entry).
  consumed_field_t* field;
  // The walk is in the owner's target that writes the key.
  bool being_written;
} sc_owned_t;

// How code uses a node while a field is consumed (sc_check_field_use).
typedef enum sc_field_use_t
{
  SC_USE_READ,
  // The receiver of a constructor call that only names the type to construct.
  SC_USE_CTOR_RECEIVER,
  SC_USE_WRITE,
  SC_USE_CONSUME,
  SC_USE_CALL,
  SC_USE_PATTERN,
  SC_USE_DEFAULT_ARG,
  SC_USE_FFI_ARG,
  // C gets the address of a local or a field, so C can read and write that
  // local or field.
  SC_USE_ADDRESS
} sc_field_use_t;

// What an error for a use of a consumed field is about.
typedef enum sc_use_group_t
{
  // A use, a write or a consume of a field that can be the consumed one.
  SC_REPORT_FIELD,
  // A write to, and a consume of, something that the consumed field was reached
  // through. C can write to what it gets the address of.
  SC_REPORT_PARENT_WRITE,
  SC_REPORT_PARENT_CONSUME,
  // A call of a method, or its address.
  SC_REPORT_METHOD,
  // The calls that a `for` makes on one iterator.
  SC_REPORT_ITERATOR,
  // The eq method that a match runs on a pattern.
  SC_REPORT_PATTERN,
  // A bare lambda that C gets.
  SC_REPORT_BARE_LAMBDA,
  SC_REPORT_INTERNAL_ERROR
} sc_use_group_t;

// Identifies an error for a use of a consumed field.
typedef struct sc_use_report_t
{
  sc_use_group_t group;
  // The node that the error is at. For SC_REPORT_ITERATOR, the hidden local
  // that holds the iterator.
  ast_t* at;
} sc_use_report_t;

static bool sc_same_use_report(sc_use_report_t* a, sc_use_report_t* b)
{
  return (a->group == b->group) && (a->at == b->at);
}

static size_t sc_use_report_hash(sc_use_report_t* r)
{
  return ponyint_hash_ptr(r->at) ^ (size_t)r->group;
}

static void sc_use_report_free(sc_use_report_t* r)
{
  POOL_FREE(sc_use_report_t, r);
}

DECLARE_HASHMAP(sc_use_reports, sc_use_reports_t, sc_use_report_t);

DEFINE_HASHMAP(sc_use_reports, sc_use_reports_t, sc_use_report_t,
  sc_use_report_hash, sc_same_use_report, sc_use_report_free);

// A TK_CONSUME that has an error because the key (def, path) is consumed.
typedef struct sc_bad_consume_t
{
  ast_t* consume;
  ast_t* def;
  const char* path;
} sc_bad_consume_t;

static bool sc_same_bad_consume(sc_bad_consume_t* a, sc_bad_consume_t* b)
{
  return (a->consume == b->consume) && (a->def == b->def) &&
    (a->path == b->path);
}

static size_t sc_bad_consume_hash(sc_bad_consume_t* c)
{
  const void* key[] = {c->consume, c->def, c->path};
  return ponyint_hash_block(key, sizeof(key));
}

static void sc_bad_consume_free(sc_bad_consume_t* c)
{
  POOL_FREE(sc_bad_consume_t, c);
}

DECLARE_HASHMAP(sc_bad_consumes, sc_bad_consumes_t, sc_bad_consume_t);

DEFINE_HASHMAP(sc_bad_consumes, sc_bad_consumes_t, sc_bad_consume_t,
  sc_bad_consume_hash, sc_same_bad_consume, sc_bad_consume_free);

// An assignment that the walk is in and that a field consume paired with, and
// the keys that those consumes consume. The walker checks each exit that leaves
// the assignment against the statuses of those keys.
typedef struct sc_owner_t
{
  ast_t* assign;
  // The number of frames that the walk was in when it entered the
  // assignment. The frames at this index and above are inside it.
  size_t frame_count;
  sc_owned_t* keys;
  size_t count;
  size_t cap;
} sc_owner_t;

// The walks of one loop condition: for each, the `inner` of the sc_start_t that
// it started from, the end that sc_walk_tracked gave for it, and whether it
// found no error. The states have only the keys that the condition uses
// (sc_cond_state).
typedef struct sc_walk_cache_t
{
  sc_state_t* in;
  sc_state_t* end;
  bool* ok;
  size_t count;
  size_t cap;
} sc_walk_cache_t;

// The walks of the loop condition `cond` that ran with the same context. The
// fields before `used` are each part of the context that a kept walk depends
// on. The frames around the condition aren't among them: a walk with an exit to
// one of them isn't kept. If a check depends on anything else that
// sc_cond_walk_fits doesn't compare, a reused walk can miss an error, and an
// invalid program compiles.
typedef struct sc_cond_walks_t
{
  ast_t* cond;
  ast_t* rewalk_while_scope;
  bool quiet;
  bool in_quiet_rewalk;
  bool in_dead_code;
  // The declarations of the locals that the condition refers to.
  sc_ast_set_t used;
  sc_walk_cache_t walks;
} sc_cond_walks_t;

// What a query from the expr pass checks for at its node.
typedef enum sc_query_t
{
  SC_QUERY_NONE,
  // Some field has no value (flow_this_incomplete).
  SC_QUERY_INCOMPLETE,
  // Some field has no value, even if the untyped code skips no part
  // (flow_this_may_be_complete).
  SC_QUERY_STAYS_INCOMPLETE,
  // The local or `this` is consumed (flow_maybe_consumed).
  SC_QUERY_CONSUMED,
  // Some target of the assignment has no value (flow_has_previous_value).
  SC_QUERY_NO_VALUE,
  // Some target of the assignment may have no value when untyped code can skip.
  SC_QUERY_MAY_HAVE_NO_VALUE
} sc_query_t;

// The states that tracked code starts with, joined.
typedef struct sc_start_t
{
  // The effects are relative to the code around the tracked code.
  sc_state_t outer;
  // The effects are relative to the tracked code: it has done nothing yet.
  sc_state_t inner;
} sc_start_t;

// Code that sc_walk_tracked is walking. The effects in the states of the
// frames at index `frame_count` and above are relative to its start.
// `start`, `live` and `dead` are each the `outer` of an sc_start_t.
typedef struct sc_tracked_t
{
  size_t frame_count;
  const sc_state_t* start;
  // `dead` is set only for the cleanup clause of a `try` or `with` that is
  // itself in code that can't run. `start` then joins `live` and `dead`, and
  // either can have no path. The paths in `dead` come from a clause inside the
  // `try` or `with` that can't run. At the frames from the context's
  // `dead_frame_floor` up to `frame_count`, their exits go to the frame's
  // `dead` states, and those of the paths in `live` go to its `live` states.
  // Below the floor, all go to `dead`.
  const sc_state_t* live;
  const sc_state_t* dead;
} sc_tracked_t;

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
  // TK_WHILE-owned TK_VAR declarations to SC_UNDEFINED.
  ast_t* rewalk_while_scope;
  // Each `this`, except the left side of a field access, that the expr pass
  // typed as if every field had a value, where some field can have none. If
  // assume_complete_this gave the `this` its type, the program has an error.
  // Otherwise the compiler does.
  sc_ast_set_t incomplete_this;
  // TK_VAR nodes that already have a "not assigned in all code paths" error,
  // an undefined-read error or a "the left side is undefined" error. A scope
  // exit doesn't report a node in this set.
  sc_ast_set_t reported_undef_vars;
  // True while the walk reports no errors and records nothing as reported.
  bool quiet;
  // True while a loop whose first walk failed walks its body, and the
  // condition after it, a second time (sc_walk_loop_backedge).
  bool in_quiet_rewalk;
  // The walks of loop conditions that a later walk can reuse
  // (sc_walk_or_reuse_cond).
  sc_cond_walks_t* cond_walks;
  size_t cond_walk_count;
  size_t cond_walk_cap;
  // During a walk that sc_walk_or_reuse_cond can keep: the lowest index of a
  // frame that an error, a return, a break or a continue has reached, or the
  // number of frames when the walk began if there was none. An exit from the
  // function counts as 0.
  size_t outermost_exit;
  // Assignments to a let or embed field already reported, so repeated walks
  // report each assignment at most once.
  sc_ast_set_t reported_reassigns;
  // Returns already reported as leaving a field of `this` undefined. A return
  // in a loop condition or a cleanup clause can be walked more than once.
  sc_ast_set_t reported_returns;
  // Reads already reported as consumed or as undefined, so repeated cleanup
  // walks report each read at most once for each error. An `addressof` whose
  // target is in one of these sets gets no second error where C gets the
  // address.
  sc_ast_set_t reported_consumed_reads;
  sc_ast_set_t reported_undef_reads;
  // Assignment targets already reported as undefined where the assignment's
  // value is used.
  sc_ast_set_t reported_undef_targets;
  // The (site, part, key) triples already reported as consumed where a loop
  // part ends (the site is the loop) or where a break or continue leaves it
  // (the site is the jump). A part or a cleanup clause can be walked more than
  // once, and each walk reports a triple at most once. The ends of a loop's
  // condition and body share the site, so the part tells them apart. `this` is
  // the key with a NULL def and a NULL path.
  sc_key_reports_t reported_loop_exits;
  // The (site, kind, key) triples already reported as an error or a return
  // (the kind) that leaves an assignment with a key it owns consumed.
  sc_key_reports_t reported_owner_exits;
  // The errors already reported for a use of a consumed field. A node can be
  // walked more than once.
  sc_use_reports_t reported_field_uses;
  // The consumes that have such an error.
  sc_bad_consumes_t bad_consumes;
  // The field paths consumed so far. An assignment that is walked again
  // consumes the same ones.
  sc_consumed_field_t* consumed_fields;
  size_t consumed_field_count;
  size_t consumed_field_cap;
  // The assignments that the walk is in and that own keys, innermost last,
  // and the number of keys that they own.
  sc_owner_t* owners;
  size_t owner_count;
  size_t owner_cap;
  size_t owned_key_count;
  // The code being tracked, innermost last.
  sc_tracked_t* tracked;
  size_t tracked_count;
  size_t tracked_cap;
  // What a query from the expr pass checks for. A query doesn't check the code
  // that runs while a field is consumed: it can be in a method that isn't typed
  // yet.
  sc_query_t query;
  // The `this`, local reference or assignment that the query is about, or NULL
  // when the walk isn't a query.
  ast_t* query_node;
  // The method body or default argument that a query starts from.
  ast_t* query_root;
  // The outermost `then` clause or repeat condition around query_node, or NULL.
  // It can be walked more than once, for paths that can run and paths that
  // can't, and for each way to a repeat condition. So the walk goes on after it
  // meets query_node, until sc_leave_query_region.
  ast_t* query_region;
  // The query has its answer, and the rest of the walk does nothing.
  bool query_done;
  // The query found what it checks for on some way to query_node.
  bool query_found;
  // Optional subtree where untyped nodes always count as skippable, isolating
  // skipping differences to untyped code outside this subtree.
  ast_t* untyped_scope;
  bool in_untyped_scope;
  // When non-NULL, points to caller-owned state recording query_node
  // reachability and the queried keys that are not SC_DEFINED at query_node.
  sc_state_t* query_state;
} sc_ctx_t;

static sc_status_t default_status_for_key(ast_t* def, const char* path)
{
  // Direct declarations default to SC_UNDEFINED; sc_begin_method seeds
  // parameters to SC_DEFINED and constructor fields to SC_UNDEFINED.
  if((def != NULL) && (path == NULL))
    return SC_UNDEFINED;

  return SC_DEFINED;
}

static bool sc_may_have_no_value(sc_status_t status)
{
  return (status & SC_UNDEFINED) != 0;
}

static bool sc_may_be_consumed(sc_status_t status)
{
  return (status & SC_CONSUMED) != 0;
}

static sc_status_t status_meet(sc_status_t a, sc_status_t b)
{
  return (sc_status_t)(a | b);
}

// Orders two nodes by their position in the source.
static int sc_pos_cmp(ast_t* a, ast_t* b)
{
  if(ast_line(a) != ast_line(b))
    return (ast_line(a) < ast_line(b)) ? -1 : 1;

  if(ast_pos(a) != ast_pos(b))
    return (ast_pos(a) < ast_pos(b)) ? -1 : 1;

  return 0;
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

static sc_consume_t sc_consume_none()
{
  sc_consume_t c;
  c.at = NULL;
  c.part = 0;
  c.unreported = 0;
  return c;
}

// The bit of sc_consume_t's `unreported` for loop depth `depth`. Depth 0, out
// of every loop, has no bit: no exit checks a consume there. Depths past 63
// share the last bit, so that a consume at such a depth stays unreported until
// the path leaves every part at depth 63 or deeper. That can report a consume
// again, but never hides one.
static uint64_t sc_depth_bit(size_t depth)
{
  if(depth == 0)
    return 0;

  return (uint64_t)1 << ((depth < 63) ? depth : 63);
}

// The bits of sc_consume_t's `unreported` for loop depth `depth` and deeper,
// for a depth of at least 1.
static uint64_t sc_depths_from(size_t depth)
{
  pony_assert(depth > 0);
  return ~(sc_depth_bit(depth) - 1);
}

// Asserts that `c` has no unreported bit for a depth deeper than its part.
// sc_accum_take_at relies on it: a record that is in no part deeper than a
// path's destination has no bit to move.
static void sc_consume_check_bits(const sc_consume_t* c)
{
  (void)c;
  pony_assert((c->unreported & 1) == 0);
  pony_assert((c->part == 0) ? (c->unreported == 0) :
    ((c->part >= 63) ||
      ((c->unreported & sc_depths_from(c->part + 1)) == 0)));
}

// The effect of code that does nothing to a key.
static sc_effect_t sc_effect_none()
{
  sc_effect_t e;
  e.kept = SC_UNDEFINED_CONSUMED;
  e.made = SC_DEFINED;
  e.consume = sc_consume_none();
  e.assigned_at = NULL;
  e.start_consumed = false;
  return e;
}

static sc_state_t sc_state_empty(bool reachable)
{
  sc_state_t s;
  s.entries = NULL;
  s.count = 0;
  s.cap = 0;
  s.this_status = SC_DEFINED;
  s.this_consume = sc_consume_none();
  s.this_effect = sc_effect_none();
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
  dst.this_consume = src->this_consume;
  dst.this_effect = src->this_effect;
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

static sc_status_t sc_state_get(const sc_state_t* s, ast_t* def,
  const char* path)
{
  size_t idx = 0;

  if(sc_state_find(s, def, path, &idx))
    return s->entries[idx].status;

  return default_status_for_key(def, path);
}

// A consume of the key that reaches this point, or NULL if it isn't consumed.
static ast_t* sc_state_consumed_at(const sc_state_t* s, ast_t* def,
  const char* path)
{
  size_t idx = 0;

  if(sc_state_find(s, def, path, &idx))
    return s->entries[idx].consume.at;

  return NULL;
}

// Gives the key of `e` a status that isn't consumed, on every path.
static void sc_entry_set_status(sc_entry_t* e, sc_status_t status)
{
  pony_assert(!sc_may_be_consumed(status));
  e->status = status;
  e->consume = sc_consume_none();
  e->effect.kept = SC_DEFINED;
  e->effect.made = status;
  e->effect.consume = sc_consume_none();
}

// The entry for the key, added with the key's default status if `s` has none.
static sc_entry_t* sc_state_entry(sc_state_t* s, ast_t* def, const char* path)
{
  size_t idx = 0;

  if(sc_state_find(s, def, path, &idx))
    return &s->entries[idx];

  sc_state_reserve(s, s->count + 1);

  if(idx < s->count)
  {
    memmove(&s->entries[idx + 1], &s->entries[idx],
      (s->count - idx) * sizeof(sc_entry_t));
  }

  sc_entry_t* e = &s->entries[idx];
  e->def = def;
  e->path = path;
  e->status = default_status_for_key(def, path);
  e->assigned_at = NULL;
  e->consume = sc_consume_none();
  e->effect = sc_effect_none();
  s->count++;
  return e;
}

// Sets a status that isn't consumed. sc_state_consume consumes a key.
static sc_entry_t* sc_state_set(sc_state_t* s, ast_t* def, const char* path,
  sc_status_t status)
{
  pony_assert(!sc_may_be_consumed(status));
  sc_entry_t* e = sc_state_entry(s, def, path);
  sc_entry_set_status(e, status);
  return e;
}

// The record of a consume at `witness`, in the loop part at `part` (0 for
// none). `reportable` is false when no exit of that part can report the
// consume (sc_consume_t's `unreported`).
static sc_consume_t sc_consume_at(ast_t* witness, size_t part, bool reportable)
{
  sc_consume_t c;
  c.at = witness;
  c.part = part;
  c.unreported = reportable ? sc_depth_bit(part) : 0;
  sc_consume_check_bits(&c);
  return c;
}

// Whether the key of `e` is a local declared within `part_scope`, the scope of
// a loop part. A field path always counts as declared outside: its object can
// outlive a loop that declares the path's root.
static bool sc_is_part_local(const sc_entry_t* e, ast_t* part_scope)
{
  pony_assert(part_scope != NULL);
  return (e->def != NULL) && (e->path == NULL) &&
    ast_is_within(e->def, part_scope);
}

// Consume the key at `witness`, in the loop part at `part` with the scope
// `part_scope` (0 and NULL for none).
static sc_entry_t* sc_state_consume(sc_state_t* s, ast_t* def,
  const char* path, ast_t* witness, size_t part, ast_t* part_scope)
{
  pony_assert((part == 0) == (part_scope == NULL));
  sc_entry_t* e = sc_state_entry(s, def, path);
  e->status = status_meet(e->status, SC_CONSUMED);
  e->consume = sc_consume_at(witness, part,
    (part_scope == NULL) || !sc_is_part_local(e, part_scope));
  e->effect.kept = (sc_status_t)(e->effect.kept & ~SC_CONSUMED);
  e->effect.made = status_meet(e->effect.made, SC_CONSUMED);
  e->effect.consume = e->consume;
  return e;
}

// Consume `this` at `witness`, in the loop part at `part` (0 for none).
static void sc_state_consume_this(sc_state_t* s, ast_t* witness, size_t part)
{
  s->this_status = SC_CONSUMED;
  s->this_consume = sc_consume_at(witness, part, true);
  s->this_effect.kept = SC_DEFINED;
  s->this_effect.made = SC_CONSUMED;
  s->this_effect.consume = s->this_consume;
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
  sc_entry_t* e = sc_state_set(s, def, path, SC_DEFINED);

  if(e->assigned_at == NULL)
    e->assigned_at = assignment;

  if(e->effect.assigned_at == NULL)
    e->effect.assigned_at = assignment;
}

static void sc_walk_cache_init(sc_walk_cache_t* cache)
{
  cache->in = NULL;
  cache->end = NULL;
  cache->ok = NULL;
  cache->count = 0;
  cache->cap = 0;
}

static void sc_walk_cache_free(sc_walk_cache_t* cache)
{
  for(size_t i = 0; i < cache->count; i++)
  {
    sc_state_free(&cache->in[i]);
    sc_state_free(&cache->end[i]);
  }

  if(cache->cap > 0)
  {
    ponyint_pool_free_size(cache->cap * sizeof(sc_state_t), cache->in);
    ponyint_pool_free_size(cache->cap * sizeof(sc_state_t), cache->end);
    ponyint_pool_free_size(cache->cap * sizeof(bool), cache->ok);
  }

  sc_walk_cache_init(cache);
}

static void sc_walk_cache_grow(sc_walk_cache_t* cache)
{
  size_t new_cap = (cache->cap == 0) ? 8 : (cache->cap * 2);
  sc_state_t* in = (sc_state_t*)ponyint_pool_alloc_size(
    new_cap * sizeof(sc_state_t));
  sc_state_t* end = (sc_state_t*)ponyint_pool_alloc_size(
    new_cap * sizeof(sc_state_t));
  bool* ok = (bool*)ponyint_pool_alloc_size(new_cap * sizeof(bool));

  if(cache->count > 0)
  {
    memcpy(in, cache->in, cache->count * sizeof(sc_state_t));
    memcpy(end, cache->end, cache->count * sizeof(sc_state_t));
    memcpy(ok, cache->ok, cache->count * sizeof(bool));
  }

  if(cache->cap > 0)
  {
    ponyint_pool_free_size(cache->cap * sizeof(sc_state_t), cache->in);
    ponyint_pool_free_size(cache->cap * sizeof(sc_state_t), cache->end);
    ponyint_pool_free_size(cache->cap * sizeof(bool), cache->ok);
  }

  cache->in = in;
  cache->end = end;
  cache->ok = ok;
  cache->cap = new_cap;
}

// Adds a walk from `in` that ended with `end`. This takes over both states.
static void sc_walk_cache_add(sc_walk_cache_t* cache, sc_state_t* in,
  sc_state_t* end, bool ok)
{
  if(cache->count == cache->cap)
    sc_walk_cache_grow(cache);

  size_t slot = cache->count++;
  cache->in[slot] = *in;
  cache->end[slot] = *end;
  cache->ok[slot] = ok;
}

// The scope of the part being walked in the loop at depth `loop_depth`, from
// the innermost loop frame at that depth at or below `frame_idx`, or NULL when
// there is no such frame.
static ast_t* sc_loop_part_scope(sc_ctx_t* ctx, size_t frame_idx,
  size_t loop_depth)
{
  for(size_t i = frame_idx + 1; i > 0; i--)
  {
    sc_frame_t* f = &ctx->frames[i - 1];

    if((f->kind == SC_FRAME_LOOP) && (f->loop_depth == loop_depth))
      return f->part_scope;
  }

  return NULL;
}

// Asserts that `e` has no unreported bit for a loop part whose scope holds the
// key's declaration (sc_consume_t's `unreported`). The parts are those of the
// loop frames at or below `frame_idx`. In a debug build only: it searches the
// frames for each bit.
static void sc_consume_check_scopes(sc_ctx_t* ctx, size_t frame_idx,
  const sc_entry_t* e)
{
#ifndef PONY_NDEBUG
  // Depths past 63 share the last bit.
  for(size_t d = 1; (d <= e->consume.part) && (d < 63); d++)
  {
    if((e->consume.unreported & sc_depth_bit(d)) == 0)
      continue;

    ast_t* scope = sc_loop_part_scope(ctx, frame_idx, d);
    pony_assert(scope != NULL);
    pony_assert(!sc_is_part_local(e, scope));
  }
#else
  (void)ctx;
  (void)frame_idx;
  (void)e;
#endif
}

// Move a record in a loop part deeper than `max_part` out to `max_part`.
// `checked` is true when the exit that the path takes checks the loop rule of
// the part it leaves, which reports the consumes in that part and deeper.
// `dest_local` is true when the key is declared within the scope of the part
// at depth `max_part` that the path goes to (sc_is_part_local). The scope of
// each part that holds that part also holds the declaration, so no exit that
// the path reaches can report the key, and the record keeps no unreported
// depths.
static void sc_consume_leave_parts(sc_consume_t* c, size_t max_part,
  bool checked, bool dest_local)
{
  if((c->at == NULL) || (c->part <= max_part))
    return;

  c->part = max_part;

  if(dest_local)
  {
    c->unreported = 0;
    return;
  }

  // Depths past 63 share the last bit, which can also hold a consume at
  // `max_part`.
  if(max_part >= 63)
    return;

  uint64_t deeper = c->unreported & sc_depths_from(max_part + 1);
  c->unreported &= ~deeper;

  if(!checked && (deeper != 0))
    c->unreported |= sc_depth_bit(max_part);

  sc_consume_check_bits(c);
}

// Move every consume record in a loop part deeper than `max_part` out to
// `max_part`. A path leaving a loop part takes its consumes out of the part.
// `checked` is as for sc_consume_leave_parts. The part that the path goes to
// is the one being walked by the innermost loop frame at depth `max_part` at
// or below the frame `from_idx`.
static void sc_state_clamp_parts(sc_ctx_t* ctx, sc_state_t* s,
  size_t max_part, bool checked, size_t from_idx)
{
  ast_t* dest_scope = sc_loop_part_scope(ctx, from_idx, max_part);
  pony_assert((max_part == 0) == (dest_scope == NULL));

  for(size_t i = 0; i < s->count; i++)
  {
    sc_entry_t* e = &s->entries[i];

    if(e->consume.part > max_part)
    {
      bool dest_local = (dest_scope != NULL) &&
        sc_is_part_local(e, dest_scope);
      sc_consume_leave_parts(&e->consume, max_part, checked, dest_local);
      sc_consume_leave_parts(&e->effect.consume, max_part, checked,
        dest_local);
      sc_consume_check_scopes(ctx, from_idx, e);
    }
  }

  sc_consume_leave_parts(&s->this_consume, max_part, checked, false);
  sc_consume_leave_parts(&s->this_effect.consume, max_part, checked, false);
}

static void sc_state_append_sorted(sc_state_t* s, const sc_entry_t* src)
{
  pony_assert((s->count == 0) ||
    (sc_key_cmp(s->entries[s->count - 1].def, s->entries[s->count - 1].path,
      src->def, src->path) < 0));
  sc_state_reserve(s, s->count + 1);
  sc_entry_t* e = &s->entries[s->count++];
  *e = *src;
}

// A write to `def`, or to its field path `prefix`, makes every longer path of
// `def` defined and not consumed: the paths now start at another object.
static void sc_state_reset_subfields(sc_state_t* s, ast_t* def,
  const char* prefix)
{
  size_t prefix_len = (prefix != NULL) ? strlen(prefix) : 0;

  for(size_t i = 0; i < s->count; i++)
  {
    sc_entry_t* e = &s->entries[i];

    if((e->def != def) || (e->path == NULL))
      continue;

    if((prefix == NULL) ||
      ((strncmp(e->path, prefix, prefix_len) == 0) &&
        (e->path[prefix_len] == '.')))
      sc_entry_set_status(e, SC_DEFINED);
  }
}

// Whether a key with this record walks the same as one with the default
// status and no record.
static bool sc_entry_is_default(const sc_entry_t* e)
{
  return (e->status == default_status_for_key(e->def, e->path)) &&
    (e->assigned_at == NULL);
}

// Whether walks from two consume records report the same errors
// (sc_state_equal). The consumes they name can differ.
static bool sc_consume_equal(const sc_consume_t* a, const sc_consume_t* b)
{
  return (a->part == b->part) && (a->unreported == b->unreported);
}

// Two equal states walk the same if sc_can_use_cond_walk accepts their effects
// too: they give the same results and report errors at the same sites for the
// same keys. Only the records of which assignment and which consume reach a
// point can differ.
//
// Reusing the walk of such a state misses no error that a new walk would add.
// Each loop-exit error is reported once for its site, part and key
// (reported_loop_exits), each error for an exit that leaves an assignment once
// for its site, kind and key (reported_owner_exits), and each consumed read, or
// address of something consumed, once for its site (reported_consumed_reads).
// The earlier walk reported them already. So it doesn't matter that a new walk
// could sort them in another order, by the consumes in its own state
// (sc_pending_cmp).
//
// Each error for a use of a consumed field is reported once, whatever keys are
// consumed there (sc_same_use_report). Which consume is in the state also
// decides whether the target of an assignment can use the key
// (sc_is_written_again). That matters only on the path of fields to the target,
// which has no clause or loop in it.
//
// Which consume reaches a point also decides which exits get Info lines:
// sc_record_consumed_exit checks whether the consume is in a `then` clause that
// the returns passed. It never decides whether there is an error.
static bool sc_state_equal(const sc_state_t* a, const sc_state_t* b)
{
  if((a->reachable != b->reachable) || (a->jumps_away != b->jumps_away) ||
    (a->this_status != b->this_status) ||
    !sc_consume_equal(&a->this_consume, &b->this_consume))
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
      if(!sc_entry_is_default(ea))
        return false;
      i++;
    }
    else if(cmp > 0)
    {
      if(!sc_entry_is_default(eb))
        return false;
      j++;
    }
    else
    {
      if((ea->status != eb->status) ||
        !sc_consume_equal(&ea->consume, &eb->consume) ||
        ((ea->assigned_at != NULL) != (eb->assigned_at != NULL)))
        return false;
      i++;
      j++;
    }
  }

  for(; i < a->count; i++)
  {
    if(!sc_entry_is_default(&a->entries[i]))
      return false;
  }

  for(; j < b->count; j++)
  {
    if(!sc_entry_is_default(&b->entries[j]))
      return false;
  }

  return true;
}

// The consume record of a join: a consume on either path, in the deeper loop
// part, with the unreported depths of both paths. The exit check of a part
// counts a consume made in the part on either path. The join names a consume
// from a path that has an unreported consume if the other path has none, so
// that a report more often names the consume it is for.
static sc_consume_t sc_join_consume(const sc_consume_t* a,
  const sc_consume_t* b)
{
  if(a->at == NULL)
    return *b;

  if(b->at == NULL)
    return *a;

  bool a_first = (a->unreported != 0) && (b->unreported == 0);
  bool b_first = (b->unreported != 0) && (a->unreported == 0);
  sc_consume_t out = *a;

  if(b_first || (!a_first && (b->part > a->part)))
    out.at = b->at;

  if(b->part > out.part)
    out.part = b->part;

  out.unreported = a->unreported | b->unreported;
  sc_consume_check_bits(&out);
  return out;
}

// The effect of code that has the effect `a` on some paths and `b` on others.
static sc_effect_t sc_join_effect(const sc_effect_t* a, const sc_effect_t* b)
{
  sc_effect_t out;
  out.kept = status_meet(a->kept, b->kept);
  out.made = status_meet(a->made, b->made);
  out.consume = sc_join_consume(&a->consume, &b->consume);
  out.assigned_at = (a->assigned_at != NULL) ? a->assigned_at :
    b->assigned_at;
  out.start_consumed = a->start_consumed && b->start_consumed;
  return out;
}

// Change the status and the consume record that a key has before some code to
// those it has after it. `effect` is the code's effect on the key.
static void sc_apply_effect(const sc_effect_t* effect, sc_status_t* status,
  sc_consume_t* consume)
{
  *status = status_meet(effect->made, (sc_status_t)(*status & effect->kept));
  *consume = sc_may_be_consumed(effect->kept) ?
    sc_join_consume(consume, &effect->consume) : effect->consume;
}

// The effect of code with the effect `first` followed by code with the effect
// `then`.
static sc_effect_t sc_compose_effect(const sc_effect_t* first,
  const sc_effect_t* then)
{
  sc_effect_t out = *first;
  out.kept = (sc_status_t)(first->kept & then->kept);
  sc_apply_effect(then, &out.made, &out.consume);

  if(out.assigned_at == NULL)
    out.assigned_at = then->assigned_at;

  return out;
}

// The effect on a key where tracked code starts: nothing yet. `before` is the
// effect of the code around it up to there, and gives `start_consumed`.
static sc_effect_t sc_start_effect(const sc_effect_t* before)
{
  sc_effect_t e = sc_effect_none();
  e.start_consumed = sc_may_be_consumed(before->made) ||
    (before->start_consumed && sc_may_be_consumed(before->kept));
  return e;
}

// Whether a key that is consumed at the second of two points of the same code
// is consumed at the first too, for each state that the code starts with.
// `from` and `to` are the effects on the key at the two points, and `status` is
// its status at the second.
static bool sc_effect_covers_consumes(const sc_effect_t* from,
  const sc_effect_t* to, sc_status_t status)
{
  // From a state where the key isn't consumed.
  if(!to->start_consumed && sc_may_be_consumed(to->made) &&
    !sc_may_be_consumed(from->made))
    return false;

  // From a state where it is.
  return !sc_may_be_consumed(status) ||
    sc_may_be_consumed(status_meet(from->kept, from->made));
}

// Append the join of `e` with a path that has no entry for its key.
static void sc_state_append_joined_default(sc_state_t* s, const sc_entry_t* e)
{
  sc_effect_t none = sc_effect_none();
  sc_entry_t joined = *e;
  joined.status = status_meet(e->status,
    default_status_for_key(e->def, e->path));
  joined.effect = sc_join_effect(&e->effect, &none);
  sc_state_append_sorted(s, &joined);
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
  out.this_consume = sc_join_consume(&a->this_consume, &b->this_consume);
  out.this_effect = sc_join_effect(&a->this_effect, &b->this_effect);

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
      sc_state_append_joined_default(&out, ea);
      i++;
    }
    else if(cmp > 0)
    {
      sc_state_append_joined_default(&out, eb);
      j++;
    }
    else
    {
      sc_entry_t joined = *ea;

      if(joined.assigned_at == NULL)
        joined.assigned_at = eb->assigned_at;

      joined.status = status_meet(ea->status, eb->status);
      joined.consume = sc_join_consume(&ea->consume, &eb->consume);
      joined.effect = sc_join_effect(&ea->effect, &eb->effect);
      sc_state_append_sorted(&out, &joined);
      i++;
      j++;
    }
  }

  for(; i < a->count; i++)
    sc_state_append_joined_default(&out, &a->entries[i]);

  for(; j < b->count; j++)
    sc_state_append_joined_default(&out, &b->entries[j]);

  return out;
}

// The state at a point of tracked code, or at its end, for the paths of `start`
// alone. `end` is the state there in a walk of the code, with effects relative
// to where the code starts. Each path of `start` has to be one that the walk
// started with, or `start` a state that sc_can_use_cond_walk or
// sc_cond_walk_fits accepts for that walk. sc_effect_t gives the rule that
// makes the result exact.
static sc_state_t sc_state_apply(const sc_state_t* start,
  const sc_state_t* end)
{
  sc_state_t out = sc_state_clone(end);
  out.this_status = start->this_status;
  out.this_consume = start->this_consume;
  sc_apply_effect(&end->this_effect, &out.this_status, &out.this_consume);
  out.this_effect = sc_compose_effect(&start->this_effect,
    &end->this_effect);
  size_t j = 0;

  for(size_t i = 0; i < out.count; i++)
  {
    sc_entry_t* e = &out.entries[i];
    const sc_effect_t* f = &end->entries[i].effect;

    while((j < start->count) && (sc_key_cmp(start->entries[j].def,
      start->entries[j].path, e->def, e->path) < 0))
      j++;

    sc_entry_t from;

    if((j < start->count) && (sc_key_cmp(start->entries[j].def,
      start->entries[j].path, e->def, e->path) == 0))
    {
      from = start->entries[j];
    }
    else
    {
      from.status = default_status_for_key(e->def, e->path);
      from.consume = sc_consume_none();
      from.assigned_at = NULL;
      from.effect = sc_effect_none();
    }

    e->status = from.status;
    e->consume = from.consume;
    sc_apply_effect(f, &e->status, &e->consume);
    e->assigned_at = (from.assigned_at != NULL) ? from.assigned_at :
      f->assigned_at;
    e->effect = sc_compose_effect(&from.effect, f);
  }

  return out;
}

// Compose the effects in `start` with those in `s`, which are relative to it.
static void sc_state_compose_effects(const sc_state_t* start, sc_state_t* s)
{
  s->this_effect = sc_compose_effect(&start->this_effect, &s->this_effect);
  size_t j = 0;

  for(size_t i = 0; i < s->count; i++)
  {
    sc_entry_t* e = &s->entries[i];
    int cmp = 1;

    while((j < start->count) && ((cmp = sc_key_cmp(start->entries[j].def,
      start->entries[j].path, e->def, e->path)) < 0))
      j++;

    if((j < start->count) && (cmp == 0))
    {
      e->effect = sc_compose_effect(&start->entries[j].effect, &e->effect);
    }
    else
    {
      sc_effect_t none = sc_effect_none();
      e->effect = sc_compose_effect(&none, &e->effect);
    }
  }
}

// Merge `live` into `accum` as a live path. `live` must not be used
// afterwards.
static void sc_accum_take(sc_state_t* accum, sc_state_t* live)
{
  live->reachable = true;
  live->jumps_away = false;

  if(!accum->reachable)
  {
    sc_state_free(accum);
    *accum = *live;
    return;
  }

  sc_state_t merged = sc_state_meet(accum, live);
  sc_state_free(live);
  sc_state_free(accum);
  *accum = merged;
}

static void sc_accum_merge(sc_state_t* accum, const sc_state_t* snapshot)
{
  sc_state_t live = sc_state_clone(snapshot);
  sc_accum_take(accum, &live);
}

static sc_start_t sc_start_empty()
{
  sc_start_t start;
  start.outer = sc_state_empty(false);
  start.inner = sc_state_empty(false);
  return start;
}

static void sc_start_free(sc_start_t* start)
{
  sc_state_free(&start->outer);
  sc_state_free(&start->inner);
}

// Add `state` to the states that the code starts with. `state` must not be used
// afterwards.
static void sc_start_take(sc_start_t* start, sc_state_t* state)
{
  pony_assert(state->reachable && !state->jumps_away);
  sc_state_t inner = sc_state_clone(state);
  inner.this_effect = sc_start_effect(&inner.this_effect);

  for(size_t i = 0; i < inner.count; i++)
    inner.entries[i].effect = sc_start_effect(&inner.entries[i].effect);

  sc_accum_take(&start->inner, &inner);
  sc_accum_take(&start->outer, state);
}

// Whether `s` has a consume record in a loop part deeper than `max_part`.
static bool sc_state_has_part_deeper(const sc_state_t* s, size_t max_part)
{
  if(s->this_consume.part > max_part)
    return true;

  for(size_t i = 0; i < s->count; i++)
  {
    if(s->entries[i].consume.part > max_part)
      return true;
  }

  return false;
}

// The state of an exit on its way out through the frames.
typedef struct sc_leaving_t
{
  // The state where the way starts, until sc_leave_to clones it. NULL after
  // that.
  const sc_state_t* from;
  // The paths that go to a frame's sc_frame_exits, and those that go to its
  // `dead` states because they started in a clause that can't run
  // (sc_tracked_t). One without a path is unreachable. The effects are
  // relative to the code that the frame is in.
  sc_state_t out;
  sc_state_t dead;
  // How much of the context's `tracked` still has to be left.
  size_t tracked_count;
} sc_leaving_t;

static sc_leaving_t sc_leaving(const sc_ctx_t* ctx, const sc_state_t* state)
{
  sc_leaving_t l;
  l.from = state;
  l.out = sc_state_empty(false);
  l.dead = sc_state_empty(false);
  l.tracked_count = ctx->tracked_count;
  return l;
}

static void sc_leaving_free(sc_leaving_t* l)
{
  sc_state_free(&l->out);
  sc_state_free(&l->dead);
}

// Take `l` out to the frame `frame_idx`, which isn't inside a frame that `l`
// is already at.
static void sc_leave_to(const sc_ctx_t* ctx, sc_leaving_t* l,
  size_t frame_idx)
{
  if(l->from != NULL)
  {
    l->out = sc_state_clone(l->from);
    l->out.reachable = true;
    l->from = NULL;
  }

  // Below the floor, every path goes to the `dead` states anyway.
  bool split = ctx->in_dead_code && (frame_idx >= ctx->dead_frame_floor);

  while((l->tracked_count > 0) &&
    (frame_idx < ctx->tracked[l->tracked_count - 1].frame_count))
  {
    const sc_tracked_t* t = &ctx->tracked[--l->tracked_count];

    if(l->dead.reachable)
      sc_state_compose_effects(t->start, &l->dead);

    if(!l->out.reachable)
      continue;

    if(!split || (t->dead == NULL))
    {
      sc_state_compose_effects(t->start, &l->out);
      continue;
    }

    sc_state_t inside = l->out;
    l->out = t->live->reachable ? sc_state_apply(t->live, &inside) :
      sc_state_empty(false);

    if(t->dead->reachable)
    {
      sc_state_t dead = sc_state_apply(t->dead, &inside);
      sc_accum_take(&l->dead, &dead);
    }

    sc_state_free(&inside);
  }
}

// As sc_accum_take, for a path that leaves every loop part deeper than
// `max_part` on its way to `accum`. Does nothing if `moved` has no path.
// `checked` and `from_idx` are as for sc_state_clamp_parts.
static void sc_accum_take_at(sc_ctx_t* ctx, sc_state_t* accum,
  sc_state_t* moved, size_t max_part, bool checked, size_t from_idx)
{
  if(!moved->reachable)
  {
    sc_state_free(moved);
    return;
  }

  if(sc_state_has_part_deeper(moved, max_part))
    sc_state_clamp_parts(ctx, moved, max_part, checked, from_idx);

  sc_accum_take(accum, moved);
}

// Take `l` to the `try` or `with` frame `frame_idx`, and merge it into `accum`,
// a state of sc_frame_exits, and `dead_accum`, the same state of the frame's
// `dead` states.
static void sc_accum_exit(sc_ctx_t* ctx, sc_state_t* accum,
  sc_state_t* dead_accum, sc_leaving_t* l, size_t frame_idx)
{
  size_t part = ctx->frames[frame_idx].loop_depth;
  sc_leave_to(ctx, l, frame_idx);
  sc_accum_take_at(ctx, accum, &l->out, part, false, frame_idx);
  sc_accum_take_at(ctx, dead_accum, &l->dead, part, false, frame_idx);
  l->out = sc_state_empty(false);
  l->dead = sc_state_empty(false);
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

static void sc_key_reports_free(sc_key_reports_t* list)
{
  if(list->items != NULL)
  {
    ponyint_pool_free_size(list->cap * sizeof(sc_key_report_t), list->items);
    list->items = NULL;
  }

  list->count = 0;
  list->cap = 0;
}

// True when `list` doesn't hold the record (site, kind, part_scope, def, path)
// yet; adds it.
static bool sc_key_reports_add(sc_key_reports_t* list, ast_t* site,
  sc_exit_kind_t kind, ast_t* part_scope, ast_t* def, const char* path)
{
  for(size_t i = 0; i < list->count; i++)
  {
    const sc_key_report_t* r = &list->items[i];

    if((r->site == site) && (r->kind == kind) &&
      (r->part_scope == part_scope) && (r->def == def) && (r->path == path))
      return false;
  }

  if(list->count == list->cap)
  {
    size_t new_cap = (list->cap == 0) ? 4 : (list->cap * 2);
    sc_key_report_t* next = (sc_key_report_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_key_report_t));

    if(list->count > 0)
      memcpy(next, list->items, list->count * sizeof(sc_key_report_t));

    if(list->items != NULL)
      ponyint_pool_free_size(list->cap * sizeof(sc_key_report_t), list->items);

    list->items = next;
    list->cap = new_cap;
  }

  sc_key_report_t* r = &list->items[list->count++];
  r->site = site;
  r->kind = kind;
  r->part_scope = part_scope;
  r->def = def;
  r->path = path;
  return true;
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

  sc_key_reports_free(&ctx->reported_loop_exits);
  sc_key_reports_free(&ctx->reported_owner_exits);
  pony_assert(ctx->owner_count == 0);

  sc_use_reports_destroy(&ctx->reported_field_uses);
  sc_bad_consumes_destroy(&ctx->bad_consumes);

  for(size_t i = 0; i < ctx->cond_walk_count; i++)
  {
    sc_ast_set_free(&ctx->cond_walks[i].used);
    sc_walk_cache_free(&ctx->cond_walks[i].walks);
  }

  if(ctx->cond_walks != NULL)
    ponyint_pool_free_size(ctx->cond_walk_cap * sizeof(sc_cond_walks_t),
      ctx->cond_walks);

  if(ctx->consumed_fields != NULL)
  {
    for(size_t i = 0; i < ctx->consumed_field_count; i++)
      consumed_field_free(ctx->consumed_fields[i].field);

    ponyint_pool_free_size(
      ctx->consumed_field_cap * sizeof(sc_consumed_field_t),
      ctx->consumed_fields);
    ctx->consumed_fields = NULL;
  }

  pony_assert(ctx->tracked_count == 0);

  if(ctx->tracked != NULL)
  {
    ponyint_pool_free_size(ctx->tracked_cap * sizeof(sc_tracked_t),
      ctx->tracked);
    ctx->tracked = NULL;
  }

  if(ctx->owners != NULL)
  {
    ponyint_pool_free_size(ctx->owner_cap * sizeof(sc_owner_t), ctx->owners);
    ctx->owners = NULL;
    ctx->owner_cap = 0;
  }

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
  e->jumps = NULL;
  e->jump_count = 0;
  e->jump_cap = 0;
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

  for(size_t i = 0; i < e->jump_count; i++)
    sc_state_free(&e->jumps[i].state);

  if(e->jumps != NULL)
    ponyint_pool_free_size(e->jump_cap * sizeof(sc_jump_t), e->jumps);

  e->jumps = NULL;
  e->jump_count = 0;
  e->jump_cap = 0;
  sc_ast_set_free(&e->while_break_seen);
  sc_ast_set_free(&e->while_break_undef);
}

static void sc_frame_init(sc_frame_t* f, sc_frame_kind_t kind, ast_t* ast,
  size_t loop_depth)
{
  f->kind = kind;
  f->ast = ast;
  f->var_within = NULL;
  f->part_scope = NULL;
  f->loop_depth = loop_depth;
  f->in_body = true;
  sc_return_sites_init(&f->returns);
  f->consumed_exits.items = NULL;
  f->consumed_exits.count = 0;
  f->consumed_exits.cap = 0;
  sc_ast_set_init(&f->leaving_undef);
  sc_exit_states_init(&f->live);
  sc_exit_states_init(&f->dead);
}

static void sc_frame_free(sc_frame_t* f)
{
  sc_return_sites_free(&f->returns);
  sc_key_reports_free(&f->consumed_exits);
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
    if(sc_state_get(state, NULL, ctx->field_names[i]) != SC_DEFINED)
      return false;
  }

  return true;
}

// Whether some path to `state` leaves a field of `this` unassigned. A field
// that is assigned and then consumed isn't defined, but it isn't unassigned.
static bool sc_has_unassigned_field(sc_ctx_t* ctx, const sc_state_t* state)
{
  for(size_t i = 0; i < ctx->field_count; i++)
  {
    if(sc_may_have_no_value(sc_state_get(state, NULL, ctx->field_names[i])))
      return true;
  }

  return false;
}

static bool sc_first_report(sc_ctx_t* ctx, sc_ast_set_t* reported, ast_t* ast);
static bool sc_consumed_fields_reported(sc_ctx_t* ctx,
  const sc_state_t* state);

static void sc_report_incomplete_return(sc_ctx_t* ctx, ast_t* site)
{
  if(sc_first_report(ctx, &ctx->reported_returns, site))
    ast_error(ctx->opt->check.errors, site,
      "all fields must be defined before constructor returns");
}

// Report each return in `returns` whose path leaves a field of `this`
// unassigned, and free `returns`. `state` is the returns' joined state. The
// check also fails for a field that is consumed in `state`, but adds no error
// for it. Code can consume a field only in an assignment that writes the field,
// so a path that brings it here consumed left that assignment or a loop part
// inside it, and the check of that exit reported the field.
static bool sc_check_constructor_returns(sc_ctx_t* ctx,
  const sc_state_t* state, sc_return_sites_t* returns)
{
  bool ok = true;

  for(size_t i = 0; i < returns->count; i++)
  {
    if(sc_has_unassigned_field(ctx, &returns->items[i].fields))
    {
      sc_report_incomplete_return(ctx, returns->items[i].site);
      ok = false;
    }
  }

  if(ok && (returns->count > 0) && !sc_all_fields_defined(ctx, state))
  {
    ok = false;

    // An exit must have reported each such field, or the compile fails with no
    // error. A quiet walk records no reports.
    if(!ctx->quiet && !sc_consumed_fields_reported(ctx, state))
    {
      // With assertions compiled out (PONY_NDEBUG without PONY_ALWAYS_ASSERT),
      // the code below reports a return.
      pony_assert(false);
      sc_report_incomplete_return(ctx, returns->items[0].site);
    }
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
    size_t idx = 0;

    if(sc_state_find(state, NULL, ctx->field_names[i], &idx))
    {
      const sc_entry_t* e = &state->entries[idx];
      sc_entry_t* to = sc_state_entry(&fields, NULL, e->path);
      *to = *e;
    }
    else
    {
      sc_state_set(&fields, NULL, ctx->field_names[i],
        default_status_for_key(NULL, ctx->field_names[i]));
    }
  }

  return fields;
}

// In the record of each return in `returns`, mark as defined each field that is
// assigned in `out`, the joined return state after a cleanup clause. A cleanup
// clause assigns, consumes or keeps each field whatever the other fields are,
// so a field that is assigned in the joined state after the clause is assigned
// after it on each return's path. That includes a field that the clause assigns
// and then leaves consumed.
static void sc_define_return_fields(sc_ctx_t* ctx, sc_return_sites_t* returns,
  const sc_state_t* out)
{
  for(size_t i = 0; i < ctx->field_count; i++)
  {
    if(sc_may_have_no_value(sc_state_get(out, NULL, ctx->field_names[i])))
      continue;

    for(size_t j = 0; j < returns->count; j++)
    {
      sc_state_set(&returns->items[j].fields, NULL, ctx->field_names[i],
        SC_DEFINED);
    }
  }
}

static void sc_add_unassigned_info(sc_ctx_t* ctx, errorframe_t* frame,
  ast_t* at, ast_t* def, const char* path);

static bool sc_check_constructor_fields(sc_ctx_t* ctx, const sc_state_t* state,
  ast_t* site)
{
  if(!ctx->is_constructor)
    return true;

  bool ok = true;

  for(size_t i = 0; i < ctx->field_count; i++)
  {
    sc_status_t st = sc_state_get(state, NULL, ctx->field_names[i]);

    if(st != SC_DEFINED)
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, ctx->fields[i],
        "field left undefined in constructor");
      ast_error_frame(&frame, site,
        "constructor with undefined fields is here");

      if(!sc_may_be_consumed(st))
        sc_add_unassigned_info(ctx, &frame, ast_childidx(site, 7), NULL,
          ctx->field_names[i]);

      errorframe_report(&frame, ctx->opt->check.errors);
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
  return !ast_is_within(def, jump) && (sc_pos_cmp(def, jump) > 0);
}

static void sc_record_var_scope_jump(sc_ctx_t* ctx, size_t frame_idx,
  sc_leaving_t* l, ast_t* jump_site)
{
  pony_assert(jump_site != NULL);

  if(ctx->in_dead_code && (frame_idx < ctx->dead_frame_floor))
    return;

  sc_frame_t* f = &ctx->frames[frame_idx];
  pony_assert(f->kind == SC_FRAME_VAR_SCOPE);
  symtab_t* symtab = ast_get_symtab(f->ast);

  if(symtab == NULL)
    return;

  sc_leave_to(ctx, l, frame_idx);
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while(l->out.reachable && ((sym = symtab_next(symtab, &i)) != NULL))
  {
    if(!sc_is_uninit_var_sym(sym))
      continue;

    if((f->var_within != NULL) && !ast_is_within(sym->def, f->var_within))
      continue;

    if(sc_declared_after_jump(sym->def, jump_site))
      continue;

    if(sc_may_have_no_value(sc_state_get(&l->out, sym->def, NULL)))
      sc_ast_set_insert(&f->leaving_undef, sym->def);
  }
}

static bool sc_check_owner_exits(sc_ctx_t* ctx, size_t keep,
  const sc_state_t* state, sc_exit_kind_t kind, ast_t* site, size_t part,
  ast_t* part_scope, const sc_frame_t* from);
static bool sc_is_noop_clause(ast_t* clause);

// An error can leave loop parts on its way to the frame `frame_idx`. Code
// doesn't have to reassign a variable that a part consumes before an error
// leaves the part.
static void sc_route_error_to_frame(sc_ctx_t* ctx, size_t frame_idx,
  sc_leaving_t* l, bool is_explicit)
{
  sc_frame_t* f = &ctx->frames[frame_idx];
  sc_exit_states_t* exits = sc_frame_exits(ctx, frame_idx);

  if((f->kind == SC_FRAME_TRY) && f->in_body)
  {
    sc_accum_exit(ctx, &exits->error_state, &f->dead.error_state, l,
      frame_idx);
    return;
  }

  pony_assert((f->kind == SC_FRAME_TRY) || (f->kind == SC_FRAME_DISPOSING));

  if(is_explicit)
    sc_accum_exit(ctx, &exits->cleanup_explicit_error_state,
      &f->dead.cleanup_explicit_error_state, l, frame_idx);
  else
    sc_accum_exit(ctx, &exits->cleanup_error_state,
      &f->dead.cleanup_error_state, l, frame_idx);
}

// Whether an exit that leaves the `try` or `with` frame `f` passes code there
// that can change its state or stop it: a `then` clause that isn't a no-op, or
// `dispose()`.
static bool sc_cleanup_changes_exit(const sc_frame_t* f)
{
  pony_assert((f->kind == SC_FRAME_TRY) || (f->kind == SC_FRAME_DISPOSING));

  if(f->kind == SC_FRAME_DISPOSING)
    return true;

  return !sc_is_noop_clause(ast_childidx(f->ast, 2));
}

// The index plus one of the innermost frame where an exit of `kind` stops or
// passes code that can change it (sc_cleanup_changes_exit), or 0 when there is
// none: the number of frames that the exit doesn't leave for the owner checks.
// An error stops in the body of a `try`, and a break or continue at its loop. A
// `then` clause that is a no-op changes no exit, so the exit is checked at its
// own site against the assignments outside the `try` too.
static size_t sc_owner_exit_keep(sc_ctx_t* ctx, sc_exit_kind_t kind)
{
  for(size_t i = ctx->frame_count; i > 0; i--)
  {
    const sc_frame_t* f = &ctx->frames[i - 1];

    if(f->kind == SC_FRAME_LOOP)
    {
      if(kind == SC_EXIT_JUMP)
        return i;

      continue;
    }

    if(f->kind == SC_FRAME_VAR_SCOPE)
      continue;

    if(((kind == SC_EXIT_ERROR) && (f->kind == SC_FRAME_TRY) && f->in_body) ||
      sc_cleanup_changes_exit(f))
      return i;
  }

  return 0;
}

// Whether an exit that has passed the cleanup of the `try` or `with` frame
// `from`, or none when `from` is NULL, is checked against the owners. An exit
// that passes a `then` clause that is a no-op was checked at its own site
// against the owners outside it.
static bool sc_owner_check_due(const sc_frame_t* from)
{
  return (from == NULL) || sc_cleanup_changes_exit(from);
}

// Whether `consume` is in the `then` clause of the frame `f`.
static bool sc_then_consumes(const sc_frame_t* f, ast_t* consume)
{
  return (f->kind == SC_FRAME_TRY) &&
    ast_is_within(consume, ast_childidx(f->ast, 2));
}

// Whether a path can reach the code that `state` is for. The rules for a
// consumed field hold only there.
static bool sc_is_live(const sc_ctx_t* ctx, const sc_state_t* state)
{
  return !ctx->in_dead_code && state->reachable && !state->jumps_away;
}

// The entry in `state` of the owned key `k` if the key is consumed and so
// blocks an exit of `kind` from leaving its assignment, or NULL. A return,
// break or continue may leave with a direct earlier field or capture of an
// object literal or lambda consumed, because the object doesn't exist yet. An
// error may not: a `try` inside the initialiser can catch it, and construction
// then completes with the field consumed.
static const sc_entry_t* sc_blocked_exit_entry(const sc_owned_t* k,
  sc_exit_kind_t kind, const sc_state_t* state)
{
  size_t idx = 0;

  if(((k->field == NULL) && (kind != SC_EXIT_ERROR)) ||
    !sc_state_find(state, k->def, k->path, &idx) ||
    !sc_may_be_consumed(state->entries[idx].status))
    return NULL;

  return &state->entries[idx];
}

// Record in `to`, the `try` or `with` frame that an exit of `kind` reaches
// with `state`, the keys that the exit carries consumed out of the assignments
// whose check waits for the frame's cleanup: those entered with fewer than
// `keep` frames. An exit at `site` (`from` is NULL) carries each such key that
// is consumed in `state`. The exits forwarded from the frame `from` carry those
// of `from`'s records of `kind` whose key is still consumed in `state`, after
// `from`'s cleanup. The returns in `returns`, which passed `from`'s cleanup,
// also carry each key that `from`'s `then` clause consumed. `returns` is NULL
// for an error.
static void sc_record_consumed_exit(sc_ctx_t* ctx, sc_frame_t* to,
  sc_exit_kind_t kind, const sc_frame_t* from, size_t keep,
  const sc_state_t* state, ast_t* site, const sc_return_sites_t* returns)
{
  if(from != NULL)
  {
    for(size_t i = 0; i < from->consumed_exits.count; i++)
    {
      const sc_key_report_t* r = &from->consumed_exits.items[i];

      if((r->kind == kind) &&
        sc_may_be_consumed(sc_state_get(state, r->def, r->path)))
        sc_key_reports_add(&to->consumed_exits, r->site, kind, NULL, r->def,
          r->path);
    }

    if(returns == NULL)
      return;
  }

  if(!sc_is_live(ctx, state))
    return;

  for(size_t i = ctx->owner_count; i > 0; i--)
  {
    const sc_owner_t* o = &ctx->owners[i - 1];

    if(o->frame_count >= keep)
      continue;

    for(size_t j = 0; j < o->count; j++)
    {
      const sc_owned_t* k = &o->keys[j];
      const sc_entry_t* e = sc_blocked_exit_entry(k, kind, state);

      if(e == NULL)
        continue;

      if(from == NULL)
      {
        sc_key_reports_add(&to->consumed_exits, site, kind, NULL, k->def,
          k->path);
      }
      else if(sc_then_consumes(from, e->consume.at))
      {
        for(size_t r = 0; r < returns->count; r++)
        {
          sc_key_reports_add(&to->consumed_exits, returns->items[r].site, kind,
            NULL, k->def, k->path);
        }
      }
    }
  }
}

static void sc_note_exit(sc_ctx_t* ctx, size_t frame_idx)
{
  if(frame_idx < ctx->outermost_exit)
    ctx->outermost_exit = frame_idx;
}

// Route an error that `error_site` raises, or that leaves the `try` or `with`
// frame `from`, whose node is `error_site`, after its cleanup clause.
static bool sc_route_error(sc_ctx_t* ctx, const sc_state_t* state,
  bool is_explicit, ast_t* jump_site, ast_t* error_site,
  const sc_frame_t* from)
{
  pony_assert(is_explicit == (jump_site != NULL));
  pony_assert((from == NULL) || (error_site == from->ast));
  size_t keep = 0;
  bool ok = true;

  if(ctx->owned_key_count > 0)
  {
    keep = sc_owner_exit_keep(ctx, SC_EXIT_ERROR);

    if(sc_owner_check_due(from))
      ok = sc_check_owner_exits(ctx, keep, state, SC_EXIT_ERROR, error_site,
        0, NULL, from);
  }

  sc_leaving_t l = sc_leaving(ctx, state);

  for(size_t i = ctx->frame_count; i > 0; i--)
  {
    sc_frame_t* f = &ctx->frames[i - 1];

    if(f->kind == SC_FRAME_VAR_SCOPE)
    {
      if(is_explicit)
        sc_record_var_scope_jump(ctx, i - 1, &l, jump_site);

      continue;
    }

    if((f->kind == SC_FRAME_TRY) || (f->kind == SC_FRAME_DISPOSING))
    {
      sc_note_exit(ctx, i - 1);
      sc_route_error_to_frame(ctx, i - 1, &l, is_explicit);

      // An error in the body of a `try` stops there; any other goes on
      // through the frame's cleanup.
      if((ctx->owned_key_count > 0) &&
        ((f->kind != SC_FRAME_TRY) || !f->in_body) &&
        (sc_frame_exits(ctx, i - 1) == &f->live))
        sc_record_consumed_exit(ctx, f, SC_EXIT_ERROR, from, keep, state,
          error_site, NULL);

      return ok;
    }
  }

  sc_note_exit(ctx, 0);
  sc_leaving_free(&l);
  return ok;
}

// Route the returns in `returns`, whose joined state is `state`, to the
// innermost `try` or `with`, or check them if there is none. `from` is the
// `try` or `with` frame whose cleanup the returns passed, and `order_site` its
// node, or `from` is NULL and `order_site` is a return. Takes ownership of
// `returns`.
static bool sc_route_return(sc_ctx_t* ctx, const sc_state_t* state,
  sc_return_sites_t* returns, ast_t* order_site, const sc_frame_t* from)
{
  size_t keep = 0;
  bool ok = true;

  if(ctx->owned_key_count > 0)
  {
    keep = sc_owner_exit_keep(ctx, SC_EXIT_RETURN);

    if(sc_owner_check_due(from))
      ok = sc_check_owner_exits(ctx, keep, state, SC_EXIT_RETURN, order_site,
        0, NULL, from);
  }

  sc_leaving_t l = sc_leaving(ctx, state);

  for(size_t i = ctx->frame_count; i > 0; i--)
  {
    sc_frame_t* f = &ctx->frames[i - 1];

    if(f->kind == SC_FRAME_VAR_SCOPE)
    {
      sc_record_var_scope_jump(ctx, i - 1, &l, order_site);
      continue;
    }

    if((f->kind == SC_FRAME_TRY) || (f->kind == SC_FRAME_DISPOSING))
    {
      sc_exit_states_t* exits = sc_frame_exits(ctx, i - 1);
      sc_note_exit(ctx, i - 1);
      sc_accum_exit(ctx, &exits->return_state, &f->dead.return_state, &l,
        i - 1);

      if(exits == &f->live)
      {
        if(ctx->owned_key_count > 0)
          sc_record_consumed_exit(ctx, f, SC_EXIT_RETURN, from, keep, state,
            order_site, returns);

        sc_return_sites_move(&f->returns, returns);
      }
      else
      {
        sc_return_sites_free(returns);
      }

      return ok;
    }
  }

  sc_note_exit(ctx, 0);
  sc_leaving_free(&l);

  if(ctx->in_dead_code)
  {
    sc_return_sites_free(returns);
    return ok;
  }

  if(!sc_check_constructor_returns(ctx, state, returns))
    ok = false;

  return ok;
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

// `at_end` is whether the local has no value on a path to the end of its scope.
// If it's false, the path can also leave the scope at another place, such as a
// jump.
static void sc_report_undef_var(sc_ctx_t* ctx, ast_t* def, const char* name,
  bool at_end)
{
  if(ctx->quiet || !sc_ast_set_insert(&ctx->reported_undef_vars, def))
    return;

  errorframe_t frame = NULL;
  ast_error_frame(&frame, def,
    "Local variable %s is not assigned a value in all code paths", name);

  ast_t* seq = ast_parent(def);

  if(at_end && (ast_id(seq) == TK_SEQ))
    sc_add_unassigned_info(ctx, &frame, seq, def, NULL);

  errorframe_report(&frame, ctx->opt->check.errors);
}

// Locals to report as not assigned in all code paths, from a scan of a
// symbol table.
typedef struct sc_undef_vars_t
{
  symbol_t** items;
  size_t count;
  size_t cap;
} sc_undef_vars_t;

static void sc_undef_vars_push(sc_undef_vars_t* v, symbol_t* sym)
{
  if(v->count == v->cap)
  {
    size_t new_cap = (v->cap == 0) ? 4 : (v->cap * 2);
    symbol_t** next = (symbol_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(symbol_t*));

    if(v->count > 0)
      memcpy(next, v->items, v->count * sizeof(symbol_t*));

    if(v->items != NULL)
      ponyint_pool_free_size(v->cap * sizeof(symbol_t*), v->items);

    v->items = next;
    v->cap = new_cap;
  }

  v->items[v->count++] = sym;
}

// Reports the locals in `v` in the order of their declarations, and frees
// `v`. A symbol table's order depends on hashing, so it can't order the
// errors. For `at_end`, see sc_report_undef_var. Returns whether `v` was empty.
static bool sc_report_undef_vars(sc_ctx_t* ctx, sc_undef_vars_t* v,
  bool at_end)
{
  for(size_t i = 1; i < v->count; i++)
  {
    symbol_t* cur = v->items[i];
    size_t j = i;

    while((j > 0) && (sc_pos_cmp(v->items[j - 1]->def, cur->def) > 0))
    {
      v->items[j] = v->items[j - 1];
      j--;
    }

    v->items[j] = cur;
  }

  for(size_t i = 0; i < v->count; i++)
    sc_report_undef_var(ctx, v->items[i]->def, v->items[i]->name,
      at_end);

  bool ok = v->count == 0;

  if(v->items != NULL)
    ponyint_pool_free_size(v->cap * sizeof(symbol_t*), v->items);

  return ok;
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

// Whether to check that every `var` declared without a value in the scope of
// `scope_ast`, in the part `within_ast`, gets one. A query reports nothing, and
// its state doesn't have every local.
static bool sc_checks_scope_vars(const sc_ctx_t* ctx, ast_t* scope_ast,
  ast_t* within_ast)
{
  return (ctx->query_node == NULL) && ast_has_scope(scope_ast) &&
    sc_has_uninit_var_within(scope_ast, within_ast);
}

static bool sc_check_scope_vars_defined_within(sc_ctx_t* ctx, ast_t* scope_ast,
  ast_t* within_ast, const sc_state_t* state)
{
  // See sc_checks_scope_vars.
  if(ctx->query_node != NULL)
    return true;

  symtab_t* symtab = ast_get_symtab(scope_ast);

  if(symtab == NULL)
    return true;

  sc_undef_vars_t undef = {NULL, 0, 0};
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(!sc_is_uninit_var_sym(sym) ||
      ((within_ast != NULL) && !ast_is_within(sym->def, within_ast)))
      continue;

    if(sc_may_have_no_value(sc_state_get(state, sym->def, NULL)))
      sc_undef_vars_push(&undef, sym);
  }

  return (undef.count == 0) || sc_report_undef_vars(ctx, &undef, true);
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

  sc_undef_vars_t undef = {NULL, 0, 0};
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(!sc_is_uninit_var_sym(sym) ||
      ((within_ast != NULL) && !ast_is_within(sym->def, within_ast)))
      continue;

    if(sc_ast_set_contains(leaving_undef, sym->def))
      sc_undef_vars_push(&undef, sym);
  }

  return (undef.count == 0) || sc_report_undef_vars(ctx, &undef, false);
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

  sc_undef_vars_t undef_vars = {NULL, 0, 0};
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
        sc_may_have_no_value(sc_state_get(body_then_cond, sym->def, NULL)))
        undef = true;

      if(!undef && else_live &&
        sc_may_have_no_value(sc_state_get(else_exit, sym->def, NULL)))
        undef = true;

      if(!undef && break_undef)
        undef = true;
    }

    if(undef)
      sc_undef_vars_push(&undef_vars, sym);
  }

  return (undef_vars.count == 0) || sc_report_undef_vars(ctx, &undef_vars,
    false);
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

    if(sc_may_have_no_value(sc_state_get(state, sym->def, NULL)))
      sc_ast_set_insert(&exits->while_break_undef, sym->def);
  }
}

// Whether `consume` holds a consume in a loop part at depth `part` or deeper
// that no exit of a loop part has reported.
static bool sc_unreported_in_part(const sc_consume_t* consume, size_t part)
{
  return (consume->unreported & sc_depths_from(part)) != 0;
}

// Whether a key or `this` in `status` with the record `consume` holds a
// consume in a loop part at depth `part` or deeper.
static bool sc_consumed_in_part(sc_status_t status,
  const sc_consume_t* consume, size_t part)
{
  return sc_may_be_consumed(status) && (consume->part >= part);
}

// Whether the loop rule of the loop part at depth `part`, whose own locals are
// those declared within `part_scope`, checks the key of `e`: the key is
// consumed in the part or deeper and isn't a local of the part
// (sc_is_part_local).
static bool sc_part_checks_entry(const sc_entry_t* e, size_t part,
  ast_t* part_scope)
{
  if(!sc_consumed_in_part(e->status, &e->consume, part))
    return false;

  return !sc_is_part_local(e, part_scope);
}

// Whether `state` holds a consume that the loop rule of the loop part at depth
// `part`, with the scope `part_scope`, checks.
static bool sc_has_checked_consume(const sc_state_t* state, size_t part,
  ast_t* part_scope)
{
  if(sc_consumed_in_part(state->this_status, &state->this_consume, part))
    return true;

  for(size_t i = 0; i < state->count; i++)
  {
    if(sc_part_checks_entry(&state->entries[i], part, part_scope))
      return true;
  }

  return false;
}

// Add a jump that leaves the loop part at depth `loop_depth`, with the scope
// `part_scope`, to `exits` of a `try` or `with`. Each jump with a consume that
// the part's loop rule checks keeps its own entry. The others share an entry
// for each kind, so that the number of states that each enclosing `try` and
// `with` sends on doesn't grow with the number of jumps.
static void sc_add_jump(sc_exit_states_t* exits, size_t loop_depth,
  ast_t* part_scope, const sc_state_t* state, bool is_continue,
  bool has_break_value, ast_t* jump_site)
{
  // A `try` or `with` frame keeps its jumps only in `jumps`.
  pony_assert(!exits->break_value_state.reachable &&
    !exits->break_novalue_state.reachable && !exits->continue_state.reachable);
  pony_assert(part_scope != NULL);
  bool shared = !sc_has_checked_consume(state, loop_depth, part_scope);

  for(size_t i = 0; i < exits->jump_count; i++)
  {
    sc_jump_t* j = &exits->jumps[i];

    if((j->is_continue != is_continue) || (j->has_value != has_break_value) ||
      (j->shared != shared))
      continue;

    if(shared || (j->site == jump_site))
    {
      sc_accum_merge(&j->state, state);
      return;
    }
  }

  if(exits->jump_count == exits->jump_cap)
  {
    size_t new_cap = (exits->jump_cap == 0) ? 4 : (exits->jump_cap * 2);
    sc_jump_t* next = (sc_jump_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_jump_t));

    if(exits->jump_count > 0)
      memcpy(next, exits->jumps, exits->jump_count * sizeof(sc_jump_t));

    if(exits->jumps != NULL)
      ponyint_pool_free_size(exits->jump_cap * sizeof(sc_jump_t), exits->jumps);

    exits->jumps = next;
    exits->jump_cap = new_cap;
  }

  sc_jump_t* j = &exits->jumps[exits->jump_count++];
  j->site = jump_site;
  j->shared = shared;
  j->is_continue = is_continue;
  j->has_value = has_break_value;
  j->state = sc_state_empty(false);
  sc_accum_merge(&j->state, state);
}

static bool sc_check_part_exit(sc_ctx_t* ctx, ast_t* site, ast_t* part_scope,
  size_t part, const sc_state_t* state);

// A break or continue that reaches its loop's frame leaves the loop part being
// walked. One that comes from a clause that can't run leaves no part, so its
// consumes aren't checked. That includes a jump to a loop inside such a
// clause.
static bool sc_route_loop_jump_to_frame(sc_ctx_t* ctx, size_t frame_idx,
  sc_leaving_t* l, bool is_continue, bool has_break_value, ast_t* jump_site)
{
  sc_frame_t* f = &ctx->frames[frame_idx];
  sc_exit_states_t* exits = sc_frame_exits(ctx, frame_idx);
  pony_assert((f->kind == SC_FRAME_TRY) ||
    (f->kind == SC_FRAME_DISPOSING) || (f->kind == SC_FRAME_LOOP));

  // Nothing after a loop depends on a jump that can't run.
  if((f->kind == SC_FRAME_LOOP) && (exits == &f->dead))
    return true;

  sc_leave_to(ctx, l, frame_idx);
  bool ok = true;

  if(f->kind != SC_FRAME_LOOP)
  {
    ast_t* part_scope = sc_loop_part_scope(ctx, frame_idx, f->loop_depth);

    if(l->out.reachable)
      sc_add_jump(exits, f->loop_depth, part_scope, &l->out, is_continue,
        has_break_value, jump_site);

    if(l->dead.reachable)
      sc_add_jump(&f->dead, f->loop_depth, part_scope, &l->dead, is_continue,
        has_break_value, jump_site);
  }
  else
  {
    // A loop frame keeps its jumps only in the joined states.
    pony_assert(exits->jump_count == 0);
    bool checked = !ctx->in_dead_code;

    if(checked &&
      !sc_check_part_exit(ctx, jump_site, f->part_scope, f->loop_depth,
        &l->out))
      ok = false;

    sc_state_t* accum = &exits->break_novalue_state;

    if(is_continue)
    {
      accum = &exits->continue_state;
    }
    else if(has_break_value)
    {
      accum = &exits->break_value_state;

      if(l->out.reachable)
        sc_record_while_value_break(f, exits, &l->out, jump_site);
    }

    sc_accum_take_at(ctx, accum, &l->out, f->loop_depth - 1, checked,
      frame_idx);
    l->out = sc_state_empty(false);
  }

  return ok;
}

// Route a break or continue at `jump_site`, or one that leaves the `try` or
// `with` frame `from` after its cleanup clause, to the innermost frame of its
// loop.
static bool sc_route_loop_jump(sc_ctx_t* ctx, const sc_state_t* state,
  bool is_continue, bool has_break_value, size_t target_loop_depth,
  ast_t* jump_site, const sc_frame_t* from)
{
  sc_leaving_t l = sc_leaving(ctx, state);
  bool ok = true;

  for(size_t i = ctx->frame_count; i > 0; i--)
  {
    sc_frame_t* f = &ctx->frames[i - 1];

    if(f->kind == SC_FRAME_VAR_SCOPE)
    {
      sc_record_var_scope_jump(ctx, i - 1, &l, jump_site);
      continue;
    }

    if(f->loop_depth == target_loop_depth)
    {
      sc_note_exit(ctx, i - 1);
      if((ctx->owned_key_count > 0) && sc_owner_check_due(from))
      {
        // The jump's loop frame or a frame inside it.
        size_t keep = sc_owner_exit_keep(ctx, SC_EXIT_JUMP);
        pony_assert((keep > 0) && (keep <= i) &&
          (ctx->frames[keep - 1].loop_depth == target_loop_depth));
        ok = sc_check_owner_exits(ctx, keep, state, SC_EXIT_JUMP, jump_site,
          target_loop_depth, sc_loop_part_scope(ctx, i - 1, target_loop_depth),
          NULL);
      }

      if(!sc_route_loop_jump_to_frame(ctx, i - 1, &l, is_continue,
        has_break_value, jump_site))
        ok = false;

      break;
    }
  }

  sc_leaving_free(&l);
  return ok;
}

// The name of the field or tuple element that `ref`, a field reference or a
// tuple element reference, names: the field's name, or `_1`, `_2` and so on.
static const char* sc_path_segment(pass_opt_t* opt, ast_t* ref)
{
  ast_t* right = ast_childidx(ref, 1);

  if(ast_id(ref) == TK_TUPLEELEMREF)
  {
    // The expr pass makes the index zero-based.
    char buf[32];
    snprintf(buf, sizeof(buf), "_%llu",
      (unsigned long long)(ast_int(right)->low + 1));
    return stringtab(opt->strtab, buf);
  }

  const char* name = ast_name(right);

  // Before the expr pass, tuple indices with leading zeros (e.g. `_01`) are
  // still TK_IDs; normalise them to match TK_TUPLEELEMREF (`_1`).
  if((ast_id(ref) == TK_DOT) && (name[0] == '_') && (name[1] == '0') &&
    (name[2] != '\0'))
  {
    const char* p = &name[1];

    while((*p >= '0') && (*p <= '9'))
      p++;

    if(*p == '\0')
    {
      const char* digits = &name[1];

      while((digits[0] == '0') && (digits[1] != '\0'))
        digits++;

      size_t len = strlen(digits) + 2;
      char* buf = (char*)ponyint_pool_alloc_size(len);
      buf[0] = '_';
      memcpy(buf + 1, digits, len - 1);
      const char* interned = stringtab(opt->strtab, buf);
      ponyint_pool_free_size(len, buf);
      return interned;
    }
  }

  return name;
}

// Resolve a static field chain (this.f, this.a.b, local.a.b, local._1.b) into
// (def, path). The chain ends at a field. Returns false when the root is a
// dynamic expression (e.g. foo().f).
static bool sc_field_key(pass_opt_t* opt, ast_t* ast, ast_t** out_def,
  const char** out_path)
{
  size_t depth = 0;
  size_t total = 0;
  const char* single_seg = NULL;
  ast_t* cur = ast;

  while((cur != NULL) && ((ast_id(cur) == TK_FVARREF) ||
    (ast_id(cur) == TK_FLETREF) || (ast_id(cur) == TK_EMBEDREF) ||
    ((ast_id(cur) == TK_DOT) && (ast_id(ast_childidx(cur, 1)) == TK_ID)) ||
    ((ast_id(cur) == TK_TUPLEELEMREF) && (depth > 0))))
  {
    const char* seg = sc_path_segment(opt, cur);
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
    const char* seg = sc_path_segment(opt, cur);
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
static bool sc_check_field_use(sc_ctx_t* ctx, sc_field_use_t use, ast_t* node,
  const sc_state_t* state);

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
        ast_sibling(receiver), ctx->opt))
        return true;
      break;

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      if(refer_def_names_constructor((ast_t*)ast_data(receiver),
        ast_sibling(receiver), ctx->opt))
      {
        bool ok = sc_walk(ctx, ast_child(receiver), state);

        if(!sc_check_field_use(ctx, SC_USE_CTOR_RECEIVER, receiver, state))
          ok = false;

        return ok;
      }
      break;

    default: {}
  }

  return sc_walk(ctx, receiver, state);
}

// Whether a walk of `clause`, a `then` or `else` clause, leaves every state as
// it is and has no exit. The clause can still run a constructor.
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

static void sc_keep_query_keys(sc_ctx_t* ctx, sc_state_t* s);

// Asserts that the effects in `end` give its statuses, for a walk from `start`.
// In a debug build only: it applies the effect on every key once more. A
// query drops the keys that it doesn't need at some points and not at others,
// so only the keys that it needs are compared.
static void sc_check_effects(sc_ctx_t* ctx, const sc_state_t* start,
  const sc_state_t* end)
{
#ifndef PONY_NDEBUG
  sc_state_t expected = sc_state_clone(end);
  sc_state_t result = sc_state_apply(start, end);

  if(ctx->query_node != NULL)
  {
    sc_keep_query_keys(ctx, &expected);
    sc_keep_query_keys(ctx, &result);
  }

  pony_assert(sc_state_equal(&result, &expected));
  sc_state_free(&expected);
  sc_state_free(&result);
#else
  (void)ctx;
  (void)start;
  (void)end;
#endif
}

// Walk `code` from `start`, and set `end` to a state that sc_state_apply takes
// to get the result of a walk from any of the states in `start`.
// If `dead` isn't NULL, `start` joins the paths in `live` and `dead`
// (sc_tracked_t). Takes `start->inner`, which is empty afterwards.
static bool sc_walk_tracked(sc_ctx_t* ctx, ast_t* code, sc_start_t* start,
  const sc_state_t* live, const sc_state_t* dead, sc_state_t* end)
{
  pony_assert((dead == NULL) || ctx->in_dead_code);

  if(ctx->tracked_count == ctx->tracked_cap)
  {
    size_t new_cap = (ctx->tracked_cap == 0) ? 8 : (ctx->tracked_cap * 2);
    sc_tracked_t* next = (sc_tracked_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_tracked_t));

    if(ctx->tracked != NULL)
    {
      memcpy(next, ctx->tracked, ctx->tracked_count * sizeof(sc_tracked_t));
      ponyint_pool_free_size(ctx->tracked_cap * sizeof(sc_tracked_t),
        ctx->tracked);
    }

    ctx->tracked = next;
    ctx->tracked_cap = new_cap;
  }

  sc_tracked_t* t = &ctx->tracked[ctx->tracked_count++];
  t->frame_count = ctx->frame_count;
  t->start = &start->outer;
  t->live = live;
  t->dead = dead;

  *end = start->inner;
  start->inner = sc_state_empty(false);
  bool ok = sc_walk(ctx, code, end);
  ctx->tracked_count--;
  sc_check_effects(ctx, &start->outer, end);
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
    (exits->jump_count > 0);
}

// Add `state` to `start` if a path reaches it.
static void sc_start_add_exit(sc_start_t* start, const sc_state_t* state)
{
  if(sc_exit_is_live(state))
  {
    sc_state_t copy = sc_state_clone(state);
    sc_start_take(start, &copy);
  }
}

static void sc_start_add_cleanup_exits(sc_start_t* start,
  const sc_exit_states_t* exits)
{
  sc_start_add_exit(start, &exits->cleanup_error_state);
  sc_start_add_exit(start, &exits->cleanup_explicit_error_state);
  sc_start_add_exit(start, &exits->return_state);

  for(size_t i = 0; i < exits->jump_count; i++)
    sc_start_add_exit(start, &exits->jumps[i].state);
}

// Take the exit `state` through a cleanup clause that sc_walk_cleanup walked to
// `end`. `end` is NULL for a clause that does nothing. Returns whether the exit
// goes on after the clause.
static bool sc_pass_cleanup(sc_state_t* state, const sc_state_t* end)
{
  if(!sc_exit_is_live(state))
    return false;

  if(end == NULL)
    return true;

  sc_state_t out = sc_state_apply(state, end);
  sc_state_free(state);
  *state = out;
  return sc_exit_is_live(state);
}

// Walk a cleanup clause once, for all the paths in `start`, and set `end` for
// sc_pass_cleanup. The parameters are as for sc_walk_tracked.
static bool sc_walk_cleanup(sc_ctx_t* ctx, ast_t* cleanup, sc_start_t* start,
  const sc_state_t* live, const sc_state_t* dead, sc_state_t* end)
{
  if(!sc_exit_is_live(&start->outer))
  {
    *end = sc_state_empty(false);
    return true;
  }

  return sc_walk_tracked(ctx, cleanup, start, live, dead, end);
}

static bool sc_forward_cleanup_exits(sc_ctx_t* ctx, sc_frame_t* saved,
  const sc_state_t* end, bool is_live)
{
  pony_assert(is_live ||
    (ctx->in_dead_code && (ctx->dead_frame_floor == ctx->frame_count)));
  sc_exit_states_t* exits = is_live ? &saved->live : &saved->dead;
  bool ok = true;

  if(sc_pass_cleanup(&exits->cleanup_error_state, end) &&
    !sc_route_error(ctx, &exits->cleanup_error_state, false, NULL, saved->ast,
      saved))
    ok = false;

  if(sc_pass_cleanup(&exits->cleanup_explicit_error_state, end) &&
    !sc_route_error(ctx, &exits->cleanup_explicit_error_state, true,
      saved->ast, saved->ast, saved))
    ok = false;

  if(sc_pass_cleanup(&exits->return_state, end))
  {
    sc_return_sites_t returns;
    sc_return_sites_init(&returns);

    if(is_live)
    {
      sc_define_return_fields(ctx, &saved->returns, &exits->return_state);
      sc_return_sites_move(&returns, &saved->returns);
    }

    if(!sc_route_return(ctx, &exits->return_state, &returns, saved->ast,
      saved))
      ok = false;
  }

  for(size_t i = 0; i < exits->jump_count; i++)
  {
    sc_jump_t* j = &exits->jumps[i];

    if(sc_pass_cleanup(&j->state, end) &&
      !sc_route_loop_jump(ctx, &j->state, j->is_continue, j->has_value,
        saved->loop_depth, j->site, saved))
      ok = false;
  }

  return ok;
}

static bool sc_finish_cleanup_frame(sc_ctx_t* ctx, sc_frame_t* saved,
  ast_t* cleanup, sc_state_t* normal_exit, const sc_state_t* fallback)
{
  bool ok = true;
  bool had_normal_exit = normal_exit->reachable && !normal_exit->jumps_away;
  bool any_jump = sc_has_cleanup_jump(&saved->live) ||
    sc_has_cleanup_jump(&saved->dead);

  // While a field is consumed, the rules for called methods apply to a
  // constructor that the clause runs.
  bool noop = (ctx->owned_key_count == 0) && sc_is_noop_clause(cleanup);
  sc_start_t live_start = sc_start_empty();
  sc_start_t dead_start = sc_start_empty();
  sc_state_t end;
  const sc_state_t* pass_end = noop ? NULL : &end;

  if(!noop)
  {
    sc_start_add_exit(&live_start, normal_exit);
    sc_start_add_cleanup_exits(&live_start, &saved->live);
    sc_start_add_cleanup_exits(&dead_start, &saved->dead);
  }

  // The exits of clauses that can't run go through the cleanup with
  // `in_dead_code` set, so that outer frames record them without changing live
  // paths. If this code itself can't run, one walk does for both kinds of exit.
  // A walk for each would double the walks with each level of nesting.
  bool prev_dead = ctx->in_dead_code;
  size_t prev_floor = ctx->dead_frame_floor;

  // A compile error reported in the cleanup doesn't stop the exits through it:
  // the walk still applies every assignment in the cleanup.
  if(prev_dead)
  {
    sc_start_t start;
    start.outer = sc_state_meet(&live_start.outer, &dead_start.outer);
    start.inner = sc_state_meet(&live_start.inner, &dead_start.inner);

    if(!sc_walk_cleanup(ctx, cleanup, &start, &live_start.outer,
      &dead_start.outer, &end))
      ok = false;

    sc_start_free(&start);
  }
  else if(!sc_walk_cleanup(ctx, cleanup, &live_start, NULL, NULL, &end))
  {
    ok = false;
  }

  sc_pass_cleanup(normal_exit, pass_end);

  if(!sc_forward_cleanup_exits(ctx, saved, pass_end, true))
    ok = false;

  ctx->in_dead_code = true;
  ctx->dead_frame_floor = ctx->frame_count;

  if(!prev_dead)
  {
    sc_state_free(&end);

    if(!sc_walk_cleanup(ctx, cleanup, &dead_start, NULL, NULL, &end))
      ok = false;
  }

  if(!sc_forward_cleanup_exits(ctx, saved, pass_end, false))
    ok = false;

  sc_start_free(&live_start);
  sc_start_free(&dead_start);
  sc_state_free(&end);
  ctx->in_dead_code = prev_dead;
  ctx->dead_frame_floor = prev_floor;

  if(!had_normal_exit)
  {
    if(saved->kind == SC_FRAME_DISPOSING)
    {
      // A consume in the body still counts after a `with` that always jumps
      // away; an assignment doesn't.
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
      // A path that jumps takes the effects of the `then` clauses that it
      // leaves to its target, not to the code after the `try`.
      if(!any_jump && !sc_is_noop_clause(cleanup))
      {
        if(!sc_walk_dead_clause(ctx, cleanup, fallback))
          ok = false;
      }

      sc_state_mark_jumping(normal_exit, fallback);
    }
  }

  return ok;
}

static const char* sc_entry_display_name(sc_ctx_t* ctx, ast_t* def,
  const char* path);

// Adds an Info line at `witness`, a consume of `name` that reaches an error.
static void sc_add_consume_info(errorframe_t* frame, ast_t* witness,
  const char* name, pass_opt_t* opt)
{
  if(witness == NULL)
    return;

  if(ast_id(witness) == TK_CONSUME)
  {
    ast_error_frame(frame, witness, "'%s' is consumed here", name);
  }
  else
  {
    ast_error_frame(frame, witness,
      "'%s' is consumed automatically here because it is returned", name);
    viewpoint_returned_note(frame, witness, name, ast_type(witness), opt);
  }
}

static bool sc_check_this_use(sc_ctx_t* ctx, ast_t* ast,
  const sc_state_t* state)
{
  if(sc_may_be_consumed(state->this_status))
  {
    if(sc_first_report(ctx, &ctx->reported_consumed_reads, ast))
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, ast,
        "can't use a consumed 'this' in an expression");
      sc_add_consume_info(&frame, state->this_consume.at, "this", ctx->opt);
      errorframe_report(&frame, ctx->opt->check.errors);
    }

    return false;
  }

  if((ctx->query_node != NULL) || !ctx->is_constructor || ctx->in_dead_code ||
    sc_all_fields_defined(ctx, state))
    return true;

  // On the left side of a field access, the expr pass types `this` without
  // flow_this_incomplete (expr_this). The checks of the field itself cover it.
  ast_t* parent = ast_parent(ast);

  switch(ast_id(parent))
  {
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      if(ast_child(parent) == ast)
        return true;
      break;

    default: {}
  }

  ast_t* type = ast_type(ast);

  if((type != NULL) && !is_typecheck_error(type) &&
    !ast_checkflag(type, AST_FLAG_INCOMPLETE))
    sc_ast_set_insert(&ctx->incomplete_this, ast);

  return true;
}

// Whether to report this error for `ast`: true once for each `ast`, which it
// records in `reported`. A quiet walk doesn't report it and records nothing.
static bool sc_first_report(sc_ctx_t* ctx, sc_ast_set_t* reported, ast_t* ast)
{
  return !ctx->quiet && sc_ast_set_insert(reported, ast);
}

// Check a read of the key (def, path) in `state` at `ast`.
static bool sc_check_status_read(sc_ctx_t* ctx, ast_t* ast,
  const sc_state_t* state, ast_t* def, const char* path)
{
  sc_status_t st = sc_state_get(state, def, path);

  if(sc_may_be_consumed(st))
  {
    if(sc_first_report(ctx, &ctx->reported_consumed_reads, ast))
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, ast,
        "can't use a consumed local or field in an expression");
      sc_add_consume_info(&frame, sc_state_consumed_at(state, def, path),
        sc_entry_display_name(ctx, def, path), ctx->opt);
      errorframe_report(&frame, ctx->opt->check.errors);
    }

    return false;
  }

  if(sc_may_have_no_value(st))
  {
    if(sc_first_report(ctx, &ctx->reported_undef_reads, ast))
    {
      if((def == NULL) && ast_has_annotation(ast_parent(ast),
        NAMED_CAPTURE_ANNOTATION, ctx->opt->strtab))
        ast_error(ctx->opt->check.errors, ast,
          "can't capture field \"%s\" before it's initialized", path);
      else
      {
        errorframe_t frame = NULL;
        ast_error_frame(&frame, ast,
          "can't use an undefined variable in an expression");
        sc_add_unassigned_info(ctx, &frame, ast, def, path);
        errorframe_report(&frame, ctx->opt->check.errors);
      }
    }

    return false;
  }

  return true;
}

// Records that a use of the local `def` in status `st` got an error, so that
// the scope exit doesn't report an unassigned local again.
static void sc_note_local_reported(sc_ctx_t* ctx, ast_t* def, sc_status_t st)
{
  if(sc_may_have_no_value(st) && !ctx->quiet)
    sc_ast_set_insert(&ctx->reported_undef_vars, def);
}

static bool sc_check_local_read(sc_ctx_t* ctx, ast_t* ast, ast_t* def,
  const sc_state_t* state)
{
  if(sc_check_status_read(ctx, ast, state, def, NULL))
    return true;

  sc_note_local_reported(ctx, def, sc_state_get(state, def, NULL));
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
        sc_state_set(state, node, NULL, SC_UNDEFINED);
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

// Whether node is a let or embed field of `this` itself. Any other receiver is
// left to verify_assign_lvalue (pass/verify.c), which rejects it.
static bool sc_is_single_assignment_key(ast_t* node, ast_t* root_def,
  const char* path)
{
  return (root_def == NULL) && (strchr(path, '.') == NULL) &&
    ((ast_id(node) == TK_FLETREF) || (ast_id(node) == TK_EMBEDREF)) &&
    (ast_id(ast_child(node)) == TK_THIS);
}

// A constructor can assign a let or embed field of this at most once on every
// path. A loop's condition and body can run more than once, so no assignment
// there is allowed, whatever the path. The verify pass reports an assignment
// outside a constructor.
static bool sc_check_single_assignment(sc_ctx_t* ctx, ast_t* node,
  ast_t* root_def, const char* path, const sc_state_t* state)
{
  ast_t* earlier = NULL;

  if(ctx->loop_depth == 0)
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

  if(ctx->loop_depth > 0)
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

// Check the target `node`, the key (def, path) in `state`, of an assignment
// whose value is used. That value is the target's previous value, so the target
// must already be assigned. An unassigned target is reported at `report_at`. A
// target in any other state gets the read check at `node`. The verify pass
// reports a target that is a declaration.
static bool sc_check_target_value(sc_ctx_t* ctx, ast_t* node,
  ast_t* report_at, const sc_state_t* state, ast_t* def, const char* path)
{
  sc_status_t st = sc_state_get(state, def, path);

  if(sc_may_be_consumed(st) || !sc_may_have_no_value(st))
    return sc_check_status_read(ctx, node, state, def, path);

  if(sc_first_report(ctx, &ctx->reported_undef_targets, report_at))
  {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, report_at,
      "the left side is undefined but its value is used");
    sc_add_unassigned_info(ctx, &frame, node, def, path);
    errorframe_report(&frame, ctx->opt->check.errors);
  }

  return false;
}

// Sets `being_written` for the key (def, path) if `assign`, the innermost
// assignment that the walk is in, owns it, and returns whether it does.
static bool sc_set_being_written(sc_ctx_t* ctx, ast_t* assign, ast_t* def,
  const char* path, bool being_written)
{
  if((ctx->owner_count == 0) ||
    (ctx->owners[ctx->owner_count - 1].assign != assign))
    return false;

  sc_owner_t* o = &ctx->owners[ctx->owner_count - 1];

  for(size_t i = 0; i < o->count; i++)
  {
    if((o->keys[i].def == def) && (o->keys[i].path == path))
    {
      o->keys[i].being_written = being_written;
      return true;
    }
  }

  return false;
}

// Whether `ast` has no record that the expr pass finished with it. A query can
// meet such a node where it runs before code that runs earlier has types
// (flow_this_incomplete), or after a type error. The expr pass makes no record
// on a call that it builds itself.
static bool sc_is_untyped(const sc_ctx_t* ctx, ast_t* ast)
{
  return (ctx->query_node != NULL) &&
    ((pass_id)ast_checkflag(ast, AST_FLAG_PASS_MASK) < PASS_EXPR);
}

static bool sc_is_value_query(sc_query_t query)
{
  return (query == SC_QUERY_NO_VALUE) ||
    (query == SC_QUERY_MAY_HAVE_NO_VALUE);
}

// Whether a query treats an untyped `ast` as code that can skip a part: the
// right operand of an `and` or `or`, or every case of a match without an else
// clause. Outside `untyped_scope`, the assignment and stays-incomplete queries
// return false so untyped code does not reject a valid program; inside
// `untyped_scope`, untyped nodes always count as skippable so only untyped
// code outside `untyped_scope` varies between walks.
static bool sc_untyped_can_skip(const sc_ctx_t* ctx, ast_t* ast)
{
  if(!sc_is_untyped(ctx, ast))
    return false;

  if(ctx->in_untyped_scope)
    return true;

  return (ctx->query != SC_QUERY_NO_VALUE) &&
    (ctx->query != SC_QUERY_STAYS_INCOMPLETE);
}

// Whether `target`, or a target in it, is the key (def, path).
static bool sc_is_target(pass_opt_t* opt, ast_t* target, ast_t* def,
  const char* path)
{
  switch(ast_id(target))
  {
    case TK_VAR:
    case TK_LET:
      return target == def;

    case TK_VARREF:
      return (path == NULL) && ((ast_t*)ast_data(target) == def);

    case TK_DOT:
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* root_def = NULL;
      const char* target_path = NULL;
      return (path != NULL) &&
        sc_field_key(opt, target, &root_def, &target_path) &&
        (root_def == def) && (target_path == path);
    }

    case TK_SEQ:
      return (ast_childcount(target) == 1) &&
        sc_is_target(opt, ast_child(target), def, path);

    case TK_TUPLE:
      for(ast_t* child = ast_child(target); child != NULL;
        child = ast_sibling(child))
      {
        if(sc_is_target(opt, child, def, path))
          return true;
      }

      return false;

    default:
      return false;
  }
}

// The first assignment to the key (def, path) in `ast`, or NULL.
static ast_t* sc_find_assignment(pass_opt_t* opt, ast_t* ast, ast_t* def,
  const char* path)
{
  if((ast_id(ast) == TK_ASSIGN) &&
    sc_is_target(opt, ast_child(ast), def, path))
    return ast;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = sc_find_assignment(opt, child, def, path);

    if(found != NULL)
      return found;
  }

  return NULL;
}

// Whether `ast` can run without running all of its parts.
static bool sc_is_branch_or_loop(pass_opt_t* opt, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_IF:
    case TK_IFTYPE_SET:
    case TK_MATCH:
    case TK_TRY:
    case TK_TRY_NO_CHECK:
    case TK_WHILE:
    case TK_REPEAT:
      return true;

    case TK_CALL:
      // An `and` or an `or` that may not run its right side.
      return ast_has_annotation(ast, SHORT_CIRCUIT_ANNOTATION, opt->strtab);

    default:
      return false;
  }
}

// The key (def, path) has no value on some path to `at`, which is a read of it,
// or a sequence if that's a path to the end of the sequence. Finds the last
// expression before that point, in the sequences around it, that assigns the
// key, and returns the outermost part of it that is a branch or a loop.
// Everything after that expression keeps the key as it is, so some path through
// it doesn't assign the key. Returns NULL if there is no such expression.
static ast_t* sc_find_partial_assignment(pass_opt_t* opt, ast_t* at,
  ast_t* def, const char* path)
{
  ast_t* end = NULL;

  for(ast_t* ast = at; ast != NULL; end = ast, ast = ast_parent(ast))
  {
    switch(ast_id(ast))
    {
      case TK_FUN:
      case TK_NEW:
      case TK_BE:
        return NULL;

      case TK_SEQ:
        break;

      default:
        continue;
    }

    ast_t* assign = NULL;

    for(ast_t* child = ast_child(ast); child != end; child = ast_sibling(child))
    {
      ast_t* found = sc_find_assignment(opt, child, def, path);

      if(found != NULL)
        assign = found;
    }

    if(assign == NULL)
      continue;

    ast_t* branch = NULL;

    for(ast_t* p = assign; p != ast; p = ast_parent(p))
    {
      if(sc_is_branch_or_loop(opt, p))
        branch = p;
    }

    return branch;
  }

  return NULL;
}

// Adds Info lines that show the branch or loop from sc_find_partial_assignment,
// if there is one.
static void sc_add_unassigned_info(sc_ctx_t* ctx, errorframe_t* frame,
  ast_t* at, ast_t* def, const char* path)
{
  pass_opt_t* opt = ctx->opt;
  ast_t* branch = sc_find_partial_assignment(opt, at, def, path);

  if(branch == NULL)
    return;

  const char* name = sc_entry_display_name(ctx, def, path);
  bool has_condition =
    (ast_id(branch) == TK_IF) || (ast_id(branch) == TK_WHILE);
  bool false_leaves_unassigned = false;

  if(has_condition)
  {
    AST_GET_CHILDREN(branch, cond, body, else_clause);
    false_leaves_unassigned =
      (sc_find_assignment(opt, cond, def, path) == NULL) &&
      (sc_find_assignment(opt, else_clause, def, path) == NULL) &&
      !ast_checkflag(else_clause, AST_FLAG_JUMPS_AWAY);
  }

  if((ast_id(branch) == TK_WHILE) && false_leaves_unassigned)
  {
    ast_error_frame(frame, branch,
      "'%s' isn't assigned on every path through this loop, because its body "
      "may not run", name);
  } else {
    ast_error_frame(frame, branch,
      "'%s' isn't assigned on every path through this %s", name,
      ((ast_id(branch) == TK_WHILE) || (ast_id(branch) == TK_REPEAT)) ?
        "loop" : "expression");
  }

  // An ifdef is an if with the constant value of its condition here.
  if(false_leaves_unassigned &&
    (ast_id(unwrap_single_seq_expr(ast_child(branch))) == TK_TRUE))
  {
    ast_error_frame(frame, ast_child(branch),
      "ponyc doesn't use the value of a condition here, so it assumes that "
      "this one can be false");
  }
}

// Drop the keys that make no difference to the query's answer. Every branch
// copies the state, so extra keys cost time. An assignment needs the keys of
// its targets. The other queries need the fields of `this`, which have no def,
// and the local that their node is a reference to.
static void sc_keep_query_keys(sc_ctx_t* ctx, sc_state_t* s)
{
  size_t kept = 0;

  bool is_value_query = sc_is_value_query(ctx->query);

  for(size_t i = 0; i < s->count; i++)
  {
    ast_t* def = s->entries[i].def;
    bool keep = is_value_query ?
      sc_is_target(ctx->opt, ast_child(ctx->query_node), def,
        s->entries[i].path) :
      ((def == NULL) || ((ast_id(ctx->query_node) != TK_THIS) &&
        ((ast_t*)ast_data(ctx->query_node) == def)));

    if(keep)
      s->entries[kept++] = s->entries[i];
  }

  s->count = kept;
}

// If a query is about `assign`, records whether its target, the key (def, path)
// in `state`, has no value.
static void sc_query_target(sc_ctx_t* ctx, ast_t* assign,
  const sc_state_t* state, ast_t* def, const char* path)
{
  if((assign == ctx->query_node) && !ctx->in_dead_code &&
    (sc_state_get(state, def, path) != SC_DEFINED))
  {
    ctx->query_found = true;

    if(ctx->query_state != NULL)
      sc_state_set(ctx->query_state, def, path, SC_UNDEFINED);
  }
}

// Walk `node`, a target or a tuple of targets of `assign`.
static bool sc_walk_assign_lhs(sc_ctx_t* ctx, ast_t* assign, ast_t* node,
  bool need_value, sc_state_t* state)
{
  if(node == NULL)
    return true;

  switch(ast_id(node))
  {
    case TK_DONTCARE:
    case TK_DONTCAREREF:
      return true;

    case TK_DOT:
    {
      // Only a query meets a target that the expr pass hasn't replaced.
      pony_assert(ctx->query_node != NULL);
      ast_t* object = ast_child(node);
      sc_walk(ctx, object, state);

      if(!state->jumps_away)
      {
        ast_t* root_def = NULL;
        const char* path = NULL;

        if(sc_field_key(ctx->opt, node, &root_def, &path))
        {
          sc_query_target(ctx, assign, state, root_def, path);
          sc_state_set(state, root_def, path, SC_DEFINED);
          sc_state_reset_subfields(state, root_def, path);
        }
      }

      return true;
    }

    case TK_SEQ:
      if(ast_childcount(node) == 1)
        return sc_walk_assign_lhs(ctx, assign, ast_child(node), need_value,
          state);
      return sc_walk(ctx, node, state);

    case TK_TUPLE:
    {
      bool ok = true;

      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_walk_assign_lhs(ctx, assign, child, need_value, state))
          ok = false;

        if(state->jumps_away)
          break;
      }

      return ok;
    }

    case TK_VAR:
    case TK_LET:
      sc_state_set(state, node, NULL, SC_DEFINED);
      sc_state_reset_subfields(state, node, NULL);
      return true;

    case TK_VARREF:
    {
      ast_t* def = (ast_t*)ast_data(node);

      if(def == NULL)
        return true;

      sc_query_target(ctx, assign, state, def, NULL);
      bool ok = true;

      if(need_value)
      {
        ok = sc_check_target_value(ctx, node, node, state, def, NULL);

        if(!ok)
          sc_note_local_reported(ctx, def, sc_state_get(state, def, NULL));
      }

      if(!sc_check_field_use(ctx, SC_USE_WRITE, node, state))
        ok = false;

      sc_state_set(state, def, NULL, SC_DEFINED);
      sc_state_reset_subfields(state, def, NULL);
      return ok;
    }

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* root_def = NULL;
      const char* path = NULL;
      bool keyed = sc_field_key(ctx->opt, node, &root_def, &path);
      bool owned = keyed &&
        sc_set_being_written(ctx, assign, root_def, path, true);
      bool ok = sc_walk(ctx, ast_child(node), state);
      bool value_ok = true;

      if(!state->jumps_away)
      {
        if(keyed)
          sc_query_target(ctx, assign, state, root_def, path);

        if(keyed && need_value)
          value_ok = sc_check_target_value(ctx, node, ast_childidx(node, 1),
            state, root_def, path);

        if(!value_ok || ((ast_id(node) == TK_FVARREF) &&
          !sc_check_field_use(ctx, SC_USE_WRITE, node, state)))
          ok = false;
      }

      if(owned)
        sc_set_being_written(ctx, assign, root_def, path, false);

      if(state->jumps_away)
        return ok;

      if(keyed)
      {
        if(ctx->is_constructor &&
          sc_is_single_assignment_key(node, root_def, path))
        {
          if(!sc_check_single_assignment(ctx, node, root_def, path, state))
            ok = false;

          sc_state_set_assigned(state, root_def, path, node);
        }
        else
        {
          sc_state_set(state, root_def, path, SC_DEFINED);
        }

        sc_state_reset_subfields(state, root_def, path);
      }

      return ok;
    }

    default:
      return sc_walk(ctx, node, state);
  }
}

// The match gets the value of `pattern` and then runs the eq method on it. If
// that returns false, the rest of the case doesn't run.
static bool sc_walk_value_pattern(sc_ctx_t* ctx, ast_t* pattern,
  sc_state_t* state, sc_state_t* fallthrough)
{
  bool ok = sc_walk(ctx, pattern, state);

  if(state->jumps_away)
    return ok;

  if(!sc_check_field_use(ctx, SC_USE_PATTERN, pattern_unwrap_seq(pattern),
    state))
    ok = false;

  sc_accum_merge(fallthrough, state);
  return ok;
}

// Merge the state at each point where the pattern can fail into `fallthrough`,
// which must already hold the state before the pattern. A type test that fails
// needs no merge. Only captures can have changed since the last merge, and
// later cases can't use them.
static bool sc_walk_pattern(sc_ctx_t* ctx, ast_t* pattern, sc_state_t* state,
  sc_state_t* fallthrough)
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
      sc_state_set(state, pattern, NULL, SC_DEFINED);
      sc_state_reset_subfields(state, pattern, NULL);
      return true;

    case TK_TUPLE:
    {
      bool ok = true;

      for(ast_t* child = ast_child(pattern); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_walk_pattern(ctx, child, state, fallthrough))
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
            return sc_walk_pattern(ctx, inner, state, fallthrough);

          default:
            break;
        }
      }

      return sc_walk_value_pattern(ctx, pattern, state, fallthrough);
    }

    default:
      return sc_walk_value_pattern(ctx, pattern, state, fallthrough);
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

// Whether `list` holds a report for the key (def, path) at any site.
static bool sc_key_reported(const sc_key_reports_t* list, ast_t* def,
  const char* path)
{
  for(size_t i = 0; i < list->count; i++)
  {
    const sc_key_report_t* r = &list->items[i];

    if((r->def == def) && (r->path == path))
      return true;
  }

  return false;
}

// Whether an exit has reported each field of `this` that is consumed in
// `state`. No field may be unassigned in `state`.
static bool sc_consumed_fields_reported(sc_ctx_t* ctx,
  const sc_state_t* state)
{
  for(size_t i = 0; i < ctx->field_count; i++)
  {
    const char* name = ctx->field_names[i];
    sc_status_t st = sc_state_get(state, NULL, name);

    if(st == SC_DEFINED)
      continue;

    pony_assert(sc_may_be_consumed(st));

    if(!sc_key_reported(&ctx->reported_owner_exits, NULL, name) &&
      !sc_key_reported(&ctx->reported_loop_exits, NULL, name))
      return false;
  }

  return true;
}

// Whether to report the exit (site, kind, part_scope, def, path): true once for
// each exit, which it records in `list`. A quiet walk doesn't report it and
// records nothing.
static bool sc_first_key_report(sc_ctx_t* ctx, sc_key_reports_t* list,
  ast_t* site, sc_exit_kind_t kind, ast_t* part_scope, ast_t* def,
  const char* path)
{
  return !ctx->quiet &&
    sc_key_reports_add(list, site, kind, part_scope, def, path);
}

// True when the exit at `site` of the loop part with the scope `part_scope`
// isn't yet reported for the key (def, path); records it.
static bool sc_first_loop_report(sc_ctx_t* ctx, ast_t* site,
  ast_t* part_scope, ast_t* def, const char* path)
{
  return sc_first_key_report(ctx, &ctx->reported_loop_exits, site,
    SC_EXIT_JUMP, part_scope, def, path);
}

static const char* sc_key_display_name(sc_ctx_t* ctx, ast_t* def,
  const char* path)
{
  if((def == NULL) && (path == NULL))
    return "this";

  return sc_entry_display_name(ctx, def, path);
}

// Reports that `name` is consumed where a loop exit at `site` leaves its loop
// part, with an Info line at `witness`.
static void sc_report_consumed_at_loop_exit(sc_ctx_t* ctx, ast_t* site,
  const char* name, ast_t* witness)
{
  errorframe_t frame = NULL;
  ast_error_frame(&frame, site,
    "identifier '%s' is consumed when the loop exits", name);
  sc_add_consume_info(&frame, witness, name, ctx->opt);
  errorframe_report(&frame, ctx->opt->check.errors);
}

// A key to report at one site, with the consume an Info line names.
typedef struct sc_pending_t
{
  ast_t* def;
  const char* path;
  const sc_consume_t* consume;
  // The owner of the key, for a report that an exit leaves an assignment.
  const sc_owner_t* owner;
  // For a node that uses a consumed field.
  consumed_field_error_t error;
} sc_pending_t;

typedef struct sc_pendings_t
{
  sc_pending_t* items;
  size_t count;
  size_t cap;
} sc_pendings_t;

static sc_pending_t* sc_pendings_push(sc_pendings_t* p, ast_t* def,
  const char* path, const sc_consume_t* consume, const sc_owner_t* owner)
{
  if(p->count == p->cap)
  {
    size_t new_cap = (p->cap == 0) ? 4 : (p->cap * 2);
    sc_pending_t* next = (sc_pending_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_pending_t));

    if(p->count > 0)
      memcpy(next, p->items, p->count * sizeof(sc_pending_t));

    if(p->items != NULL)
      ponyint_pool_free_size(p->cap * sizeof(sc_pending_t), p->items);

    p->items = next;
    p->cap = new_cap;
  }

  sc_pending_t* e = &p->items[p->count++];
  memset(e, 0, sizeof(sc_pending_t));
  e->def = def;
  e->path = path;
  e->consume = consume;
  e->owner = owner;
  return e;
}

static void sc_pendings_free(sc_pendings_t* p)
{
  if(p->items != NULL)
    ponyint_pool_free_size(p->cap * sizeof(sc_pending_t), p->items);

  p->items = NULL;
  p->count = 0;
  p->cap = 0;
}

// Orders two reports at one site by the position of the consume that each
// names, then by name. The walker's state is in pointer order, which depends
// on allocation, so it can't order the errors.
static int sc_pending_cmp(sc_ctx_t* ctx, const sc_pending_t* a,
  const sc_pending_t* b)
{
  ast_t* wa = a->consume->at;
  ast_t* wb = b->consume->at;

  if((wa != NULL) && (wb != NULL))
  {
    int cmp = sc_pos_cmp(wa, wb);

    if(cmp != 0)
      return cmp;
  }
  else if(wa != wb)
  {
    return (wa == NULL) ? 1 : -1;
  }

  return strcmp(sc_key_display_name(ctx, a->def, a->path),
    sc_key_display_name(ctx, b->def, b->path));
}

static void sc_pendings_sort(sc_ctx_t* ctx, sc_pendings_t* p)
{
  for(size_t i = 1; i < p->count; i++)
  {
    sc_pending_t cur = p->items[i];
    size_t j = i;

    while((j > 0) && (sc_pending_cmp(ctx, &p->items[j - 1], &cur) > 0))
    {
      p->items[j] = p->items[j - 1];
      j--;
    }

    p->items[j] = cur;
  }
}

// Report the key (def, path), or `this` for a NULL def and path, with the
// record `consume`, at the exit `site` of the loop part at depth `part` with
// the scope `part_scope`. The end of the part and a break or continue don't
// report a consume that an exit of a loop inside the part already reported on
// every path that brings it here, so that an outer loop doesn't report the
// consume again.
static void sc_report_loop_exit(sc_ctx_t* ctx, ast_t* site, ast_t* part_scope,
  size_t part, ast_t* def, const char* path, const sc_consume_t* consume)
{
  if(!sc_unreported_in_part(consume, part))
  {
    // The part fails the loop rule, so an exit must have reported the key, or
    // the compile fails with no error. A quiet walk records no reports.
    if(ctx->quiet || sc_key_reported(&ctx->reported_loop_exits, def, path))
      return;

    // With assertions compiled out (PONY_NDEBUG without PONY_ALWAYS_ASSERT),
    // the code below reports the key.
    pony_assert(false);
  }

  if(!sc_first_loop_report(ctx, site, part_scope, def, path))
    return;

  sc_report_consumed_at_loop_exit(ctx, site,
    sc_key_display_name(ctx, def, path), consume->at);
}

// Enter the owner frame of `assign`, an assignment that the walk is in. The
// frames inside the assignment are those whose node is within it.
static sc_owner_t* sc_push_owner(sc_ctx_t* ctx, ast_t* assign)
{
  if(ctx->owner_count == ctx->owner_cap)
  {
    size_t new_cap = (ctx->owner_cap == 0) ? 8 : (ctx->owner_cap * 2);
    sc_owner_t* next = (sc_owner_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_owner_t));

    if(ctx->owner_count > 0)
      memcpy(next, ctx->owners, ctx->owner_count * sizeof(sc_owner_t));

    if(ctx->owners != NULL)
      ponyint_pool_free_size(ctx->owner_cap * sizeof(sc_owner_t), ctx->owners);

    ctx->owners = next;
    ctx->owner_cap = new_cap;
  }

  size_t frame_count = ctx->frame_count;

  while((frame_count > 0) &&
    ast_is_within(ctx->frames[frame_count - 1].ast, assign))
    frame_count--;

  sc_owner_t* o = &ctx->owners[ctx->owner_count++];
  o->assign = assign;
  o->frame_count = frame_count;
  o->keys = NULL;
  o->count = 0;
  o->cap = 0;
  return o;
}

// Leave the assignment `assign` with `state`, and its owner frame if it has
// one.
static void sc_leave_assign(sc_ctx_t* ctx, ast_t* assign,
  const sc_state_t* state)
{
  if((ctx->owner_count == 0) ||
    (ctx->owners[ctx->owner_count - 1].assign != assign))
    return;

  sc_owner_t* o = &ctx->owners[--ctx->owner_count];

  // The assignment writes each key that it owns (pair_field_consume in
  // pass/refer.c).
  for(size_t i = 0; i < o->count; i++)
  {
    pony_assert(state->jumps_away || !sc_may_be_consumed(
      sc_state_get(state, o->keys[i].def, o->keys[i].path)));
  }

  (void)state;
  ctx->owned_key_count -= o->count;

  if(o->keys != NULL)
    ponyint_pool_free_size(o->cap * sizeof(sc_owned_t), o->keys);
}

// The assignment that `consume`, a consume of a field, pairs with: the nearest
// enclosing one that can pair with it (refer_can_pair_field_consume). NULL if
// there is none.
static ast_t* sc_paired_assign(sc_ctx_t* ctx, ast_t* consume)
{
  ast_t* assign = ast_parent(consume);

  while((assign != NULL) && !refer_can_pair_field_consume(ctx->opt, assign))
  {
    switch(ast_id(assign))
    {
      case TK_NEW:
      case TK_BE:
      case TK_FUN:
        return NULL;

      default: {}
    }

    assign = ast_parent(assign);
  }

  return assign;
}

// The consumed field (def, path), which `ref` refers to.
static consumed_field_t* sc_get_consumed_field(sc_ctx_t* ctx, ast_t* ref,
  ast_t* def, const char* path)
{
  for(size_t i = 0; i < ctx->consumed_field_count; i++)
  {
    sc_consumed_field_t* f = &ctx->consumed_fields[i];

    if((f->def == def) && (f->path == path))
      return f->field;
  }

  if(ctx->consumed_field_count == ctx->consumed_field_cap)
  {
    size_t cap = ctx->consumed_field_cap;
    size_t new_cap = (cap == 0) ? 4 : (cap * 2);
    sc_consumed_field_t* next = (sc_consumed_field_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_consumed_field_t));

    if(cap > 0)
    {
      memcpy(next, ctx->consumed_fields, cap * sizeof(sc_consumed_field_t));
      ponyint_pool_free_size(cap * sizeof(sc_consumed_field_t),
        ctx->consumed_fields);
    }

    ctx->consumed_fields = next;
    ctx->consumed_field_cap = new_cap;
  }

  sc_consumed_field_t* f = &ctx->consumed_fields[ctx->consumed_field_count++];
  f->def = def;
  f->path = path;
  f->field = consumed_field_new(ref);
  return f->field;
}

// Record that the assignment that `consume` pairs with, which the walk is in,
// owns the key (def, path). pass/refer.c has already checked that the
// assignment writes the key. `field_ref` refers to the key if it is a field,
// and is NULL if it is a local. The assignment doesn't own the key of a consume
// that can't run.
static void sc_own_key(sc_ctx_t* ctx, const sc_state_t* state, ast_t* consume,
  ast_t* def, const char* path, ast_t* field_ref)
{
  // A query doesn't make the checks that use the owned keys. It can also walk
  // an assignment whose consume has a type but whose target has an error.
  if((ctx->query_node != NULL) || !sc_is_live(ctx, state))
    return;

  ast_t* assign = sc_paired_assign(ctx, consume);

  if(assign == NULL)
    return;

  sc_owner_t* o = NULL;

  if((ctx->owner_count > 0) &&
    (ctx->owners[ctx->owner_count - 1].assign == assign))
    o = &ctx->owners[ctx->owner_count - 1];
  else
    o = sc_push_owner(ctx, assign);

  for(size_t i = 0; i < o->count; i++)
  {
    if((o->keys[i].def == def) && (o->keys[i].path == path))
      return;
  }

  if(o->count == o->cap)
  {
    size_t new_cap = (o->cap == 0) ? 2 : (o->cap * 2);
    sc_owned_t* next = (sc_owned_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_owned_t));

    if(o->count > 0)
      memcpy(next, o->keys, o->count * sizeof(sc_owned_t));

    if(o->keys != NULL)
      ponyint_pool_free_size(o->cap * sizeof(sc_owned_t), o->keys);

    o->keys = next;
    o->cap = new_cap;
  }

  ctx->owned_key_count++;
  sc_owned_t* k = &o->keys[o->count++];
  k->def = def;
  k->path = path;
  k->field = (field_ref != NULL) ?
    sc_get_consumed_field(ctx, field_ref, def, path) : NULL;
  k->being_written = false;
}

// The most Info lines that sc_add_exit_infos adds to one error.
#define SC_MAX_EXIT_INFOS 3

// Adds Info lines at the first SC_MAX_EXIT_INFOS exits of `kind`, in source
// order, that reached the cleanup of `from` with the key of `r` consumed.
// `name` is the key's name. When there are more exits, the last line counts the
// rest.
static void sc_add_exit_infos(errorframe_t* frame, const sc_frame_t* from,
  sc_exit_kind_t kind, const sc_pending_t* r, const char* name)
{
  ast_t* first[SC_MAX_EXIT_INFOS];
  size_t kept = 0;
  size_t total = 0;

  for(size_t i = 0; i < from->consumed_exits.count; i++)
  {
    const sc_key_report_t* c = &from->consumed_exits.items[i];

    if((c->kind != kind) || (c->def != r->def) || (c->path != r->path))
      continue;

    total++;

    if(kept < SC_MAX_EXIT_INFOS)
      kept++;
    else if(sc_pos_cmp(c->site, first[kept - 1]) >= 0)
      continue;

    size_t j = kept - 1;

    while((j > 0) && (sc_pos_cmp(first[j - 1], c->site) > 0))
    {
      first[j] = first[j - 1];
      j--;
    }

    first[j] = c->site;
  }

  const char* exit = (kind == SC_EXIT_ERROR) ? "error" : "return";
  const char* clause = (from->kind == SC_FRAME_TRY) ? "the then clause" :
    "the dispose() call";

  for(size_t i = 0; i < kept; i++)
  {
    size_t others = (i == (SC_MAX_EXIT_INFOS - 1)) ? (total - kept) : 0;

    if(others == 0)
    {
      ast_error_frame(frame, first[i], "this %s reaches %s with '%s' consumed",
        exit, clause, name);
    }
    else
    {
      ast_error_frame(frame, first[i],
        "this %s and " __zu " other%s reach %s with '%s' consumed", exit,
        others, (others == 1) ? "" : "s", clause, name);
    }
  }
}

// Reports that the exit `site` of `kind` leaves the assignment of `r` while
// the key of `r` is consumed. `part_scope` is the scope of the loop part that
// a break or continue leaves. `from` is the `try` or `with` frame whose
// cleanup an error or a return passed, or NULL.
static void sc_report_owner_exit(sc_ctx_t* ctx, sc_exit_kind_t kind,
  ast_t* site, ast_t* part_scope, const sc_frame_t* from,
  const sc_pending_t* r)
{
  const char* name = sc_key_display_name(ctx, r->def, r->path);

  if(kind == SC_EXIT_JUMP)
  {
    // The loop rule reports a key at the same site and part only once, so
    // the jump's arrival at its loop doesn't report the key again.
    if(sc_first_loop_report(ctx, site, part_scope, r->def, r->path))
      sc_report_consumed_at_loop_exit(ctx, site, name, r->consume->at);

    return;
  }

  if(!sc_first_key_report(ctx, &ctx->reported_owner_exits, site, kind, NULL,
    r->def, r->path))
    return;

  errorframe_t frame = NULL;

  if(from == NULL)
  {
    ast_error_frame(&frame, site,
      "this %s leaves the assignment to '%s' while '%s' is consumed",
      (kind == SC_EXIT_ERROR) ? "error" : "return", name, name);
  }
  else
  {
    ast_error_frame(&frame, site,
      "%s that passes through %s leaves the assignment to '%s' while '%s' is "
      "consumed", (kind == SC_EXIT_ERROR) ? "an error" : "a return",
      (from->kind == SC_FRAME_TRY) ? "the then clause of this try" :
        "the dispose() call of this with", name, name);
  }

  ast_error_frame(&frame, r->owner->assign, "the assignment to '%s' is here",
    name);
  sc_add_consume_info(&frame, r->consume->at, name, ctx->opt);

  if(from != NULL)
    sc_add_exit_infos(&frame, from, kind, r, name);

  errorframe_report(&frame, ctx->opt->check.errors);
}

// An error, a return, or a break or continue can't leave an assignment while
// a key that a consume in it paired with is consumed. Checks the exit of
// `kind` at `site` with `state`, which goes to the frame at index `keep - 1`,
// or out of the function when `keep` is 0. It leaves the assignments entered
// with `keep` frames or more. A break or continue leaves the loop part at
// depth `part` with the scope `part_scope`, and isn't an error for a consume
// that has no unreported depth in the part: an exit of a loop inside the part
// reported the consume, or the consume is outside the part, in an assignment
// around the loop that the jump doesn't leave. `from` is the `try` or `with`
// frame whose cleanup an error or a return passed, or NULL. An exit from a
// clause that can't run leaves nothing.
static bool sc_check_owner_exits(sc_ctx_t* ctx, size_t keep,
  const sc_state_t* state, sc_exit_kind_t kind, ast_t* site, size_t part,
  ast_t* part_scope, const sc_frame_t* from)
{
  if((ctx->owned_key_count == 0) || !sc_is_live(ctx, state))
    return true;

  sc_pendings_t pending = {NULL, 0, 0};

  for(size_t i = ctx->owner_count; i > 0; i--)
  {
    const sc_owner_t* o = &ctx->owners[i - 1];

    if(o->frame_count < keep)
      break;

    for(size_t j = 0; j < o->count; j++)
    {
      const sc_owned_t* k = &o->keys[j];
      const sc_entry_t* e = sc_blocked_exit_entry(k, kind, state);

      if((e == NULL) || ((kind == SC_EXIT_JUMP) &&
        !sc_unreported_in_part(&e->consume, part)))
        continue;

      sc_pendings_push(&pending, k->def, k->path, &e->consume, o);
    }
  }

  bool ok = pending.count == 0;
  sc_pendings_sort(ctx, &pending);

  for(size_t i = 0; i < pending.count; i++)
    sc_report_owner_exit(ctx, kind, site, part_scope, from, &pending.items[i]);

  sc_pendings_free(&pending);
  return ok;
}

// The hidden local that is the receiver of the method reference `ast`, or NULL.
// The calls that a `for` makes on its iterator have one.
static ast_t* sc_hidden_receiver(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_FUNREF:
    case TK_BEREF:
    {
      ast_t* receiver = ast_child(method_ref_unqualified(ast));

      if(((ast_id(receiver) == TK_LETREF) || (ast_id(receiver) == TK_VARREF)) &&
        is_name_internal_test(ast_name(ast_child(receiver))))
        return (ast_t*)ast_data(receiver);

      return NULL;
    }

    default:
      return NULL;
  }
}

// Records that `consume` has an error because the key (def, path) is consumed.
static void sc_add_bad_consume(sc_ctx_t* ctx, ast_t* consume, ast_t* def,
  const char* path)
{
  sc_bad_consume_t key = {consume, def, path};
  size_t index = HASHMAP_UNKNOWN;

  if(sc_bad_consumes_get(&ctx->bad_consumes, &key, &index) != NULL)
    return;

  sc_bad_consume_t* added = POOL_ALLOC(sc_bad_consume_t);
  *added = key;
  sc_bad_consumes_putindex(&ctx->bad_consumes, added, index);
}

// Whether sc_add_bad_consume recorded `consume` for the key (def, path).
static bool sc_is_bad_consume(sc_ctx_t* ctx, ast_t* consume, ast_t* def,
  const char* path)
{
  sc_bad_consume_t key = {consume, def, path};
  size_t index = HASHMAP_UNKNOWN;
  return sc_bad_consumes_get(&ctx->bad_consumes, &key, &index) != NULL;
}

// What the use of `node` runs, or lets C run: the reference to the method that
// it calls or takes the address of, or the bare lambda that it passes to C.
// NULL for a direct use of a field, a local or `this`.
static ast_t* sc_used_code(sc_field_use_t use, ast_t* node)
{
  switch(use)
  {
    case SC_USE_CALL:
    case SC_USE_PATTERN:
    case SC_USE_FFI_ARG:
      return node;

    case SC_USE_DEFAULT_ARG:
      pony_assert(ast_id(ast_parent(node)) == TK_POSITIONALARGS);
      return ast_child(ast_parent(ast_parent(node)));

    default:
      return NULL;
  }
}

// Whether `ast` is a pattern of a case or a part of one.
static bool sc_is_pattern(ast_t* ast)
{
  ast_t* parent = ast_parent(ast);

  while((ast_id(parent) == TK_SEQ) || (ast_id(parent) == TK_TUPLE))
  {
    ast = parent;
    parent = ast_parent(ast);
  }

  return (ast_id(parent) == TK_CASE) && (ast_child(parent) == ast);
}

// The name of the method that `code` refers to, or that a match calls on it.
static const char* sc_method_ref_name(ast_t* code)
{
  return sc_is_pattern(code) ? "eq" :
    ast_name(ast_childidx(method_ref_unqualified(code), 1));
}

// The error to report for `error`. `code` is what sc_used_code returns for the
// use. An error in code that the use runs is reported at `code`, or at the
// iterator of a `for`.
static sc_use_report_t sc_use_report(const consumed_field_error_t* error,
  ast_t* code)
{
  sc_use_report_t r = {SC_REPORT_FIELD, error->at};

  switch(error->kind)
  {
    case CONSUMED_FIELD_UNRESOLVED_METHOD:
    case CONSUMED_FIELD_IFTYPE_SOURCE:
      r.group = SC_REPORT_INTERNAL_ERROR;
      return r;

    default: {}
  }

  if(code != NULL)
  {
    ast_t* iterator = sc_hidden_receiver(code);

    if(iterator != NULL)
    {
      r.group = SC_REPORT_ITERATOR;
      r.at = iterator;
    }
    else
    {
      r.group = sc_is_pattern(code) ? SC_REPORT_PATTERN :
        is_method_ref(code) ? SC_REPORT_METHOD : SC_REPORT_BARE_LAMBDA;
      r.at = code;
    }

    return r;
  }

  if(error->kind == CONSUMED_FIELD_PARENT_WRITE)
    r.group = SC_REPORT_PARENT_WRITE;
  else if(error->kind == CONSUMED_FIELD_PARENT_CONSUME)
    r.group = SC_REPORT_PARENT_CONSUME;

  return r;
}

// True when the error `r` isn't reported yet; records it.
static bool sc_first_use_report(sc_ctx_t* ctx, const sc_use_report_t* r)
{
  sc_use_report_t key = *r;
  size_t index = HASHMAP_UNKNOWN;

  if(sc_use_reports_get(&ctx->reported_field_uses, &key, &index) != NULL)
    return false;

  sc_use_report_t* added = POOL_ALLOC(sc_use_report_t);
  *added = *r;
  sc_use_reports_putindex(&ctx->reported_field_uses, added, index);
  return true;
}

// Adds the error for a direct use of a field, a local or `this` to `frame`.
// `name` is the consumed field's name.
static void sc_add_direct_use(sc_ctx_t* ctx, errorframe_t* frame,
  const sc_pending_t* r, const sc_use_report_t* report, const char* name)
{
  ast_t* at = report->at;
  ast_t* used = (report->group == SC_REPORT_PARENT_CONSUME) ?
    unwrap_single_seq_expr(ast_childidx(at, 1)) : at;
  ast_t* def = NULL;
  const char* path = NULL;
  bool has_name = true;

  switch(ast_id(used))
  {
    case TK_THIS:
      break;

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      def = (ast_t*)ast_data(used);
      break;

    default:
      has_name = sc_field_key(ctx->opt, used, &def, &path);
  }

  const char* used_name = has_name ? sc_key_display_name(ctx, def, path) :
    ast_name(ast_childidx(used, 1));
  bool same_key = has_name && (def == r->def) && (path == r->path);
  // A local in an object literal can have the name of one outside it.
  bool same_name = has_name && !same_key && (strcmp(used_name, name) == 0);
  bool is_address = ast_id(ast_parent(at)) == TK_ADDRESS;
  const char* to_c = is_address ? " to C" : "";

  switch(report->group)
  {
    case SC_REPORT_PARENT_WRITE:
    {
      const char* write = is_address ? "pass the address of" : "assign to";

      if(same_name)
        ast_error_frame(frame, at,
          "can't %s this '%s'%s while another '%s' is consumed, because the "
          "consumed one can be reached through it", write, used_name, to_c,
          name);
      else if(has_name)
        ast_error_frame(frame, at,
          "can't %s '%s'%s while '%s' is consumed, because '%s' can be "
          "reached through it", write, used_name, to_c, name, name);
      else
        ast_error_frame(frame, at,
          "can't %s field '%s' of this expression%s while '%s' is consumed, "
          "because '%s' can be reached through it", write, used_name, to_c,
          name, name);
      break;
    }

    // Only a field that is reached from a local, a parameter or `this` can be
    // consumed, so the consumed one has a name.
    case SC_REPORT_PARENT_CONSUME:
      pony_assert(has_name);

      if(same_name)
        ast_error_frame(frame, at,
          "can't consume this '%s' while another '%s' is consumed, because "
          "the consumed one can be reached through it", used_name, name);
      else
        ast_error_frame(frame, at,
          "can't consume '%s' while '%s' is consumed, because '%s' can be "
          "reached through it", used_name, name, name);
      break;

    default:
    {
      const char* use = is_address ? "pass the address of" : "use";

      // A read or a consume of the consumed field itself is an error of
      // sc_check_status_read, and its address is one of sc_check_address, so
      // this is an assignment.
      if(same_key)
        ast_error_frame(frame, at, "can't assign to '%s' while it's consumed",
          name);
      else if(same_name)
        ast_error_frame(frame, at,
          "can't %s this '%s'%s while another '%s' is consumed, because the "
          "compiler can't tell them apart", use, used_name, to_c, name);
      else if(has_name)
        ast_error_frame(frame, at,
          "can't %s '%s'%s while '%s' is consumed, because the compiler can't "
          "tell them apart", use, used_name, to_c, name);
      else
        ast_error_frame(frame, at,
          "can't %s field '%s' of this expression%s while '%s' is consumed, "
          "because the compiler can't tell them apart", use, used_name, to_c,
          name);
    }
  }
}

// Adds an Info line at the place in the called code that has the error `error`.
// `name` is the consumed field's name.
static void sc_add_callee_info(errorframe_t* frame,
  const consumed_field_error_t* error, const char* name)
{
  switch(error->kind)
  {
    case CONSUMED_FIELD_USE:
      ast_error_frame(frame, error->at,
        "this uses field '%s', which the compiler can't tell apart from the "
        "consumed field", ast_name(ast_childidx(error->at, 1)));
      break;

    case CONSUMED_FIELD_PARENT_WRITE:
      ast_error_frame(frame, error->at,
        (ast_id(ast_parent(error->at)) == TK_ADDRESS) ?
          "this can give C the address of a field that '%s' was consumed "
          "through" :
          "this can assign to a field that '%s' was consumed through", name);
      break;

    case CONSUMED_FIELD_PARENT_CONSUME:
      ast_error_frame(frame, error->at,
        "this can consume a field that '%s' was consumed through", name);
      break;

    case CONSUMED_FIELD_UNKNOWN_METHOD:
      if(sc_hidden_receiver(error->at) != NULL)
        ast_error_frame(frame, error->at,
          "the compiler can't tell which methods this loop calls");
      else
        ast_error_frame(frame, error->at,
          "the compiler can't tell which method '%s' is here",
          sc_method_ref_name(error->at));
      break;

    case CONSUMED_FIELD_UNKNOWN_BARE_LAMBDA:
      ast_error_frame(frame, error->at,
        "the compiler can't tell which code C can call here");
      break;

    default:
      pony_assert(false);
  }
}

// Adds the error for a call of `method_ref`, or for its address, to `frame`.
// `unknown` is true when the error is that the method that runs isn't known.
// `name` is the consumed field's name.
static void sc_add_method_use(errorframe_t* frame, ast_t* at,
  ast_t* method_ref, bool unknown, const char* name)
{
  const char* method = sc_method_ref_name(method_ref);

  if(ast_id(ast_parent(method_ref)) != TK_ADDRESS)
    ast_error_frame(frame, at, "can't call '%s' while '%s' is consumed%s",
      method, name,
      unknown ? ", because the compiler can't tell which method runs" : "");
  else if(unknown)
    ast_error_frame(frame, at,
      "can't pass the address of '%s' to C while '%s' is consumed, because "
      "the compiler can't tell which method '%s' is here", method, name,
      method);
  else
    ast_error_frame(frame, at,
      "can't pass the address of '%s' to C while '%s' is consumed", method,
      name);
}

// Reports the error of `pending[i]`. Later items with the same error share it.
// For each consumed field there is an Info line at the place in the code that
// runs, unless that place is `code` itself, and one at the consume. `code` is
// as for sc_use_report.
static void sc_report_field_use(sc_ctx_t* ctx, const sc_pendings_t* pending,
  size_t i, sc_use_report_t* report, ast_t* code)
{
  const sc_pending_t* first = &pending->items[i];
  const char* name = sc_key_display_name(ctx, first->def, first->path);
  bool unknown = (first->error.kind == CONSUMED_FIELD_UNKNOWN_METHOD) &&
    (first->error.at == code);
  bool in_callee = false;
  errorframe_t frame = NULL;

  switch(report->group)
  {
    case SC_REPORT_FIELD:
    case SC_REPORT_PARENT_WRITE:
    case SC_REPORT_PARENT_CONSUME:
      sc_add_direct_use(ctx, &frame, first, report, name);
      break;

    case SC_REPORT_METHOD:
      in_callee = true;
      sc_add_method_use(&frame, report->at, code, unknown, name);
      break;

    case SC_REPORT_PATTERN:
      in_callee = true;
      ast_error_frame(&frame, report->at,
        "can't compare with the eq method of this pattern while '%s' is "
        "consumed%s", name, unknown ?
          ", because the compiler can't tell which method runs" : "");
      break;

    case SC_REPORT_BARE_LAMBDA:
      in_callee = true;
      ast_error_frame(&frame, report->at,
        "can't pass this bare lambda to C while '%s' is consumed", name);
      break;

    case SC_REPORT_ITERATOR:
      in_callee = true;
      ast_error_frame(&frame, report->at,
        "can't iterate here while '%s' is consumed%s", name, unknown ?
          ", because the compiler can't tell which methods this loop calls" :
          "");
      break;

    case SC_REPORT_INTERNAL_ERROR:
      if(first->error.kind == CONSUMED_FIELD_UNRESOLVED_METHOD)
        ast_error_frame(&frame, report->at,
          "internal error: the method '%s' referred to here does not resolve "
          "on its receiver", sc_method_ref_name(report->at));
      else
        ast_error_frame(&frame, report->at,
          "internal error: this iftype isn't in the default argument it is a "
          "copy of");
      break;
  }

  for(; i < pending->count; i++)
  {
    const sc_pending_t* r = &pending->items[i];
    sc_use_report_t other = sc_use_report(&r->error, code);

    if(!sc_same_use_report(&other, report))
      continue;

    // More than one of the assignments that the walk is in can own the key.
    // Those items are next to each other, and have the same error.
    if((i > 0) && (pending->items[i - 1].def == r->def) &&
      (pending->items[i - 1].path == r->path))
      continue;

    name = sc_key_display_name(ctx, r->def, r->path);

    if(in_callee && (r->error.at != code))
      sc_add_callee_info(&frame, &r->error, name);

    sc_add_consume_info(&frame, r->consume->at, name, ctx->opt);
  }

  errorframe_report(&frame, ctx->opt->check.errors);
}

// `pending` has the errors for the use of `node`. Reports each one that isn't
// reported yet.
static void sc_report_field_uses(sc_ctx_t* ctx, const sc_pendings_t* pending,
  sc_field_use_t use, ast_t* node)
{
  ast_t* code = sc_used_code(use, node);

  for(size_t i = 0; i < pending->count; i++)
  {
    const sc_pending_t* r = &pending->items[i];
    sc_use_report_t report = sc_use_report(&r->error, code);

    if(use == SC_USE_CONSUME)
      sc_add_bad_consume(ctx, node, r->def, r->path);

    if(sc_first_use_report(ctx, &report))
      sc_report_field_use(ctx, pending, i, &report, code);
  }
}

// Whether the use of `node` is an error because the key `k`, a field path, is
// consumed.
static bool sc_field_use_error(sc_ctx_t* ctx, const sc_owned_t* k,
  sc_field_use_t use, ast_t* node, consumed_field_error_t* error)
{
  switch(use)
  {
    case SC_USE_READ:
      return consumed_field_use_error(k->field, node, error);

    case SC_USE_CTOR_RECEIVER:
    {
      // `f.create()` and `this.f.create()` only use the type of the consumed
      // field `f`. Codegen must not read such a receiver
      // (receiver_has_no_effects in codegen/gencall.c), or it reads the
      // consumed field.
      ast_t* def = NULL;
      const char* path = NULL;

      if((ast_id(node) != TK_FVARREF) ||
        ((ast_id(ast_child(node)) == TK_THIS) &&
          sc_field_key(ctx->opt, node, &def, &path) && (def == k->def) &&
          (path == k->path)))
        return false;

      return consumed_field_use_error(k->field, node, error);
    }

    case SC_USE_WRITE:
    case SC_USE_ADDRESS:
      return consumed_field_write_error(k->field, node, error);

    case SC_USE_CONSUME:
      return consumed_field_consume_error(k->field, node, error);

    case SC_USE_CALL:
      return is_method_ref(node) &&
        consumed_field_call_error(k->field, ctx->opt, node, error);

    case SC_USE_PATTERN:
      return consumed_field_pattern_error(k->field, ctx->opt, node, error);

    case SC_USE_DEFAULT_ARG:
      return consumed_field_default_arg_error(k->field, ctx->opt, node, error);

    case SC_USE_FFI_ARG:
      return consumed_field_ffi_arg_error(k->field, ctx->opt, node, error);
  }

  pony_assert(false);
  return false;
}

// Whether the target `node`, a local or a `var` field, is consumed in `state`,
// and its consume or the consume `k_consume` of the key `k` has an error
// because of the other. The write to `node` then has no error of its own, as in
// `h = f(consume h)`: the consume is the mistake.
static bool sc_target_consume_reported(sc_ctx_t* ctx, ast_t* node,
  const sc_state_t* state, const sc_owned_t* k, ast_t* k_consume)
{
  ast_t* def = NULL;
  const char* path = NULL;

  if(ast_id(node) == TK_VARREF)
    def = (ast_t*)ast_data(node);
  else if(!sc_field_key(ctx->opt, node, &def, &path))
    return false;

  ast_t* consume = sc_state_consumed_at(state, def, path);

  return (consume != NULL) &&
    (sc_is_bad_consume(ctx, consume, k->def, k->path) ||
      sc_is_bad_consume(ctx, k_consume, def, path));
}

// Whether the walk is in the target that writes the key (def, path) again after
// `consume`, and so can use the key: the target of an assignment that `consume`
// is in. The target of an assignment nested in that one can't. It writes a
// field that is still consumed.
//
// Both assignments can consume the key, on different paths. Where the paths
// join, the state names only one of the consumes. If it names the one in the
// inner assignment, this returns true and the write gets no error, although the
// outer consume reaches it on the other path. The program is rejected all the
// same: the outer consume also reaches the inner one, which has an error.
static bool sc_is_written_again(const sc_ctx_t* ctx, ast_t* def,
  const char* path, ast_t* consume)
{
  for(size_t i = 0; i < ctx->owner_count; i++)
  {
    const sc_owner_t* o = &ctx->owners[i];

    for(size_t j = 0; j < o->count; j++)
    {
      const sc_owned_t* k = &o->keys[j];

      if(k->being_written && (k->def == def) && (k->path == path) &&
        ast_is_within(consume, o->assign))
        return true;
    }
  }

  return false;
}

// Checks the use of `node` in `state` against the rules of consumed_field.h for
// each field that is consumed there. A clause that can't run uses nothing.
static bool sc_check_field_use(sc_ctx_t* ctx, sc_field_use_t use, ast_t* node,
  const sc_state_t* state)
{
  if((ctx->owned_key_count == 0) || !sc_is_live(ctx, state))
    return true;

  sc_pendings_t pending = {NULL, 0, 0};

  for(size_t i = 0; i < ctx->owner_count; i++)
  {
    const sc_owner_t* o = &ctx->owners[i];

    for(size_t j = 0; j < o->count; j++)
    {
      const sc_owned_t* k = &o->keys[j];
      size_t idx = 0;
      consumed_field_error_t error;

      if((k->field == NULL) ||
        !sc_state_find(state, k->def, k->path, &idx) ||
        !sc_may_be_consumed(state->entries[idx].status))
        continue;

      const sc_consume_t* consume = &state->entries[idx].consume;

      if(sc_is_written_again(ctx, k->def, k->path, consume->at) ||
        !sc_field_use_error(ctx, k, use, node, &error))
        continue;

      if((use == SC_USE_WRITE) &&
        sc_target_consume_reported(ctx, node, state, k, consume->at))
        continue;

      sc_pending_t* r = sc_pendings_push(&pending, k->def, k->path, consume,
        NULL);
      r->error = error;
    }
  }

  bool ok = pending.count == 0;

  // A quiet walk reports nothing.
  if(!ok && !ctx->quiet)
  {
    sc_pendings_sort(ctx, &pending);
    sc_report_field_uses(ctx, &pending, use, node);
  }

  sc_pendings_free(&pending);
  return ok;
}

// Checks the local or the field `target` in `state`, where C gets its address.
// It needs a value there, as it does where the `addressof` is evaluated: a
// later argument can consume it.
static bool sc_check_address(sc_ctx_t* ctx, ast_t* target,
  const sc_state_t* state)
{
  ast_t* def = NULL;
  const char* path = NULL;
  bool has_key = false;

  switch(ast_id(target))
  {
    case TK_VARREF:
      def = (ast_t*)ast_data(target);
      has_key = def != NULL;
      break;

    case TK_FVARREF:
      has_key = sc_field_key(ctx->opt, target, &def, &path);
      break;

    default:
      return true;
  }

  // `target` may have no value where the `addressof` is evaluated, and that is
  // already reported. A consume of `target` in a later argument has its own
  // error.
  if(sc_ast_set_contains(&ctx->reported_undef_reads, target))
    return false;

  if(has_key && sc_may_be_consumed(sc_state_get(state, def, path)))
  {
    if(sc_first_report(ctx, &ctx->reported_consumed_reads, target))
    {
      const char* name = sc_key_display_name(ctx, def, path);
      errorframe_t frame = NULL;
      ast_error_frame(&frame, target,
        "can't pass the address of '%s' to C while it's consumed", name);
      sc_add_consume_info(&frame, sc_state_consumed_at(state, def, path), name,
        ctx->opt);
      errorframe_report(&frame, ctx->opt->check.errors);
    }

    return false;
  }

  return sc_check_field_use(ctx, SC_USE_ADDRESS, target, state);
}

// Whether `ast` is the last expression of a positional argument of an FFI call,
// so that sc_check_ffi_arg checks it.
static bool sc_is_ffi_arg_value(ast_t* ast)
{
  ast_t* arg = ast_parent(ast);

  return (ast_id(arg) == TK_SEQ) && (ast_sibling(ast) == NULL) &&
    (ast_id(ast_parent(arg)) == TK_POSITIONALARGS) &&
    (ast_id(ast_parent(ast_parent(arg))) == TK_FFICALL);
}

// Checks what C gets from the positional argument `arg` of an FFI call. `state`
// is the one after all the arguments, because C can't use any of them before.
static bool sc_check_ffi_arg(sc_ctx_t* ctx, ast_t* arg,
  const sc_state_t* state)
{
  ast_t* value = (ast_id(arg) == TK_SEQ) ? ast_childlast(arg) : arg;

  // If `value` gives C a bare lambda, C can call it. The position of a partial
  // application is its `(`, so an error for an argument that is only that is
  // reported at `arg`, which starts at the receiver.
  if(ast_id(value) != TK_ADDRESS)
    return sc_check_field_use(ctx, SC_USE_FFI_ARG,
      (ast_child(arg) == value) ? arg : value, state);

  ast_t* target = ast_child(value);

  // C can call the method.
  if(is_method_ref(target))
    return sc_check_field_use(ctx, SC_USE_CALL, target, state);

  return sc_check_address(ctx, target, state);
}

// A loop part (a condition or a body) that consumes a variable declared
// outside the part must reassign it before the part ends and before a break or
// continue leaves the part. `state` is the state where the part at loop depth
// `part` ends or a jump leaves it. `site` is the loop for an end, and the jump
// for a jump. `part_scope` holds the locals declared within the part
// (sc_cond_part_scope for a condition).
static bool sc_check_part_exit(sc_ctx_t* ctx, ast_t* site, ast_t* part_scope,
  size_t part, const sc_state_t* state)
{
  pony_assert(part_scope != NULL);

  if(!state->reachable || state->jumps_away)
    return true;

  sc_pendings_t pending = {NULL, 0, 0};

  if(sc_consumed_in_part(state->this_status, &state->this_consume, part))
    sc_pendings_push(&pending, NULL, NULL, &state->this_consume, NULL);

  for(size_t i = 0; i < state->count; i++)
  {
    const sc_entry_t* e = &state->entries[i];

    if(sc_part_checks_entry(e, part, part_scope))
      sc_pendings_push(&pending, e->def, e->path, &e->consume, NULL);
  }

  bool ok = pending.count == 0;
  sc_pendings_sort(ctx, &pending);

  for(size_t i = 0; i < pending.count; i++)
  {
    const sc_pending_t* r = &pending.items[i];
    sc_report_loop_exit(ctx, site, part_scope, part, r->def, r->path,
      r->consume);
  }

  sc_pendings_free(&pending);
  return ok;
}

// Whether a walk from `from` also covers a walk from `state`. Both are states
// in the same tracked code, or both are outside any. A walk from `from` covers
// one from `state` if, for each state that the code starts with, each key that
// is consumed in `state` is consumed in `from` too. Skips the keys declared
// within `except`, if it isn't NULL.
//
// Comparing the joined statuses isn't enough. If one of the states that the
// code starts with has a key consumed, the key's status is SC_CONSUMED in both
// `from` and `state`, and says nothing about a consume between them that
// matters for the others.
//
// SC_UNDEFINED needs no check. A key gets that bit only where it is declared,
// where the constructor starts for a field, and before the second walk of a
// body for the body's locals (sc_reset_loop_locals). Code declares a local
// before it reads it.
static bool sc_walk_covers(const sc_state_t* from, const sc_state_t* state,
  ast_t* except)
{
  if(!sc_effect_covers_consumes(&from->this_effect, &state->this_effect,
    state->this_status))
    return false;

  sc_effect_t none = sc_effect_none();

  for(size_t i = 0; i < state->count; i++)
  {
    const sc_entry_t* e = &state->entries[i];

    if((except != NULL) && (e->def != NULL) && ast_is_within(e->def, except))
      continue;

    size_t idx = 0;
    const sc_effect_t* f = sc_state_find(from, e->def, e->path, &idx) ?
      &from->entries[idx].effect : &none;

    if(!sc_effect_covers_consumes(f, &e->effect, e->status))
      return false;
  }

  return true;
}

// Whether the back edge, which goes to the loop's body with `next`, needs a
// second walk of the body after the walk from `base`. The locals declared
// within `scope_ast` are new in each iteration.
static bool sc_outer_state_degraded(ast_t* scope_ast, const sc_state_t* base,
  const sc_state_t* next)
{
  return next->reachable && !next->jumps_away &&
    !sc_walk_covers(base, next, scope_ast);
}

// Whether the end of the walk of a loop's condition from `from` serves for a
// walk from `state` too. For each state that the code starts with, both must
// have the same keys consumed. If only `from` has a key consumed, a loop in the
// condition can need a second walk for `state` that the walk from `from` didn't
// do, because the consume in that loop changes nothing for `from`.
static bool sc_can_use_cond_walk(const sc_state_t* from,
  const sc_state_t* state)
{
  return sc_state_equal(from, state) && sc_walk_covers(from, state, NULL) &&
    sc_walk_covers(state, from, NULL);
}

static void sc_reset_loop_locals(ast_t* scope_ast, sc_state_t* state)
{
  for(size_t i = 0; i < state->count; i++)
  {
    sc_entry_t* e = &state->entries[i];

    if((e->def != NULL) && ast_is_within(e->def, scope_ast))
      sc_entry_set_status(e, default_status_for_key(e->def, e->path));
  }
}

static bool sc_walk_positional_args(sc_ctx_t* ctx, ast_t* positional,
  sc_state_t* state)
{
  bool ok = true;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if(arg_is_omitted(arg, ctx->opt->strtab))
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

  // Bool's `and` and `or` can skip their right operand. This call may have no
  // type yet.
  if(sc_untyped_can_skip(ctx, ast) && flow_is_untyped_skippable(ctx->opt, ast))
    is_short_circuit = true;

  // In a query, the expression that is called may not be a method reference.
  ast_t* unqualified = is_method_ref(lhs) ?
    method_ref_unqualified(lhs) : lhs;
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

  // Call evaluation order must match codegen/gencall.c (gen_call_maybe_narrow
  // and special_case_operator) and verify/exits.c (exits_call): infix binary
  // operators evaluate the receiver before the right operand; all other calls
  // evaluate arguments in written order before the receiver. If these disagree,
  // codegen can read a variable before it is assigned or after it is consumed.
  if(is_short_circuit)
  {
    // The method is Bool's, so the call can't use a consumed field. In a query
    // it may not be, but a query doesn't check those uses.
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

    if(!state->jumps_away && (ast_id(question) == TK_QUESTION) &&
      !sc_route_error(ctx, state, false, NULL, question, NULL))
      ok = false;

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

      // The expr pass moves named arguments to the positional ones, so only a
      // query meets them here.
      if(!sc_walk(ctx, named, state))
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

  if(ctx->owned_key_count > 0)
  {
    // The default arguments run after the receiver. They were walked where they
    // are written, but the code they run can still use a consumed field.
    for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
    {
      if(arg_is_omitted(arg, ctx->opt->strtab) &&
        !sc_check_field_use(ctx, SC_USE_DEFAULT_ARG, arg, state))
        ok = false;
    }

    if(!sc_check_field_use(ctx, SC_USE_CALL, lhs, state))
      ok = false;
  }

  if(!state->jumps_away && (ast_id(question) == TK_QUESTION) &&
    !sc_route_error(ctx, state, false, NULL, question, NULL))
    ok = false;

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
    // The state that the next case or the else clause starts with. At first,
    // it is the state after the operand. After each case, it is the join of
    // the states at each point where that case can fail.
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
        bool track_case_vars =
          ((ast_id(pattern) != TK_NONE) &&
            sc_checks_scope_vars(ctx, the_case, pattern)) ||
          ((ast_id(body) != TK_NONE) &&
            sc_checks_scope_vars(ctx, the_case, body));

        if(track_case_vars)
          sc_push_var_scope_frame(ctx, the_case, NULL);

        if(!sc_walk_pattern(ctx, pattern, &cs, &fallthrough))
          case_ok = false;

        if(!cs.jumps_away && (ast_id(guard) != TK_NONE))
        {
          if(!sc_walk(ctx, guard, &cs))
            case_ok = false;

          if(!cs.jumps_away)
          {
            // A case with no pattern can't fail before its guard.
            if(ast_id(pattern) == TK_NONE)
            {
              sc_state_free(&fallthrough);
              fallthrough = sc_state_clone(&cs);
            }
            else
            {
              sc_accum_merge(&fallthrough, &cs);
            }
          }
        }

        // Every non-jumping path through an unparenthesized match guard must
        // assign any `var` local declared directly in that guard, because a
        // false guard exits the case without running its body.
        sc_state_t after_guard = sc_state_empty(false);
        bool has_after_guard = false;

        if(!cs.jumps_away && (ast_id(guard) != TK_NONE) &&
          sc_checks_scope_vars(ctx, the_case, guard))
        {
          after_guard = sc_state_clone(&cs);
          has_after_guard = true;
        }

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

    // An untyped match without an else clause may not be exhaustive, unless
    // its typed operand and unguarded case patterns cover the operand type.
    bool has_else = sc_is_untyped(ctx, ast) ?
      ((ast_id(else_clause) != TK_NONE) ||
        (sc_untyped_can_skip(ctx, ast) &&
          flow_is_untyped_skippable(ctx->opt, ast))) :
      match_has_else_path(ast);

    if(has_else)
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

// Call it when every way into `region` is walked, except those of a loop's
// later trips. A later trip can't find a variable without a value that the
// first one didn't, unless a loop leaves one consumed, which is an error.
static void sc_leave_query_region(sc_ctx_t* ctx, ast_t* region)
{
  if(ctx->query_region == region)
    ctx->query_done = true;
}

// Call it where the walk reaches query_node. `found` is what the query finds
// there.
static void sc_meet_query_node(sc_ctx_t* ctx, sc_state_t* state, bool found)
{
  if(ctx->query_state != NULL)
  {
    if(!ctx->in_dead_code)
    {
      ctx->query_state->reachable = true;

      if(!sc_is_value_query(ctx->query))
      {
        for(size_t i = 0; i < ctx->field_count; i++)
        {
          if(sc_state_get(state, NULL, ctx->field_names[i]) != SC_DEFINED)
            sc_state_set(ctx->query_state, NULL, ctx->field_names[i],
              SC_UNDEFINED);
        }
      }
    }

    if(ctx->query_region == NULL)
      ctx->query_done = true;

    state->jumps_away = true;
    return;
  }

  if(found && !ctx->in_dead_code)
    ctx->query_found = true;

  // Another way into the region can't undo what the query found.
  if((ctx->query_region == NULL) || ctx->query_found)
    ctx->query_done = true;

  // What follows the node on this path can't change the answer.
  state->jumps_away = true;
}

// Whether a query finds what it checks for at query_node, a `this` or a
// reference to a local.
static bool sc_query_node_found(sc_ctx_t* ctx, const sc_state_t* state)
{
  if((ctx->query == SC_QUERY_INCOMPLETE) ||
    (ctx->query == SC_QUERY_STAYS_INCOMPLETE))
    return !sc_all_fields_defined(ctx, state);

  pony_assert(ctx->query == SC_QUERY_CONSUMED);

  if(ast_id(ctx->query_node) == TK_THIS)
    return sc_may_be_consumed(state->this_status);

  return sc_may_be_consumed(
    sc_state_get(state, (ast_t*)ast_data(ctx->query_node), NULL));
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

  sc_leave_query_region(ctx, then_clause);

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

static void sc_add_used_locals(sc_ast_set_t* used, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      sc_ast_set_insert(used, (ast_t*)ast_data(ast));
      break;

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    sc_add_used_locals(used, child);
}

// The walks of `cond` that ran with the same context as now. The pointer is
// good until the next call.
static sc_cond_walks_t* sc_cond_walks(sc_ctx_t* ctx, ast_t* cond)
{
  for(size_t i = 0; i < ctx->cond_walk_count; i++)
  {
    sc_cond_walks_t* c = &ctx->cond_walks[i];

    if((c->cond == cond) &&
      (c->rewalk_while_scope == ctx->rewalk_while_scope) &&
      (c->quiet == ctx->quiet) &&
      (c->in_quiet_rewalk == ctx->in_quiet_rewalk) &&
      (c->in_dead_code == ctx->in_dead_code))
      return c;
  }

  if(ctx->cond_walk_count == ctx->cond_walk_cap)
  {
    size_t new_cap = (ctx->cond_walk_cap == 0) ? 8 : (ctx->cond_walk_cap * 2);
    sc_cond_walks_t* next = (sc_cond_walks_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_cond_walks_t));

    if(ctx->cond_walk_count > 0)
      memcpy(next, ctx->cond_walks,
        ctx->cond_walk_count * sizeof(sc_cond_walks_t));

    if(ctx->cond_walks != NULL)
      ponyint_pool_free_size(ctx->cond_walk_cap * sizeof(sc_cond_walks_t),
        ctx->cond_walks);

    ctx->cond_walks = next;
    ctx->cond_walk_cap = new_cap;
  }

  sc_cond_walks_t* c = &ctx->cond_walks[ctx->cond_walk_count++];
  c->cond = cond;
  c->rewalk_while_scope = ctx->rewalk_while_scope;
  c->quiet = ctx->quiet;
  c->in_quiet_rewalk = ctx->in_quiet_rewalk;
  c->in_dead_code = ctx->in_dead_code;
  sc_ast_set_init(&c->used);
  sc_add_used_locals(&c->used, cond);
  sc_walk_cache_init(&c->walks);
  return c;
}

// Whether a walk of the condition can depend on the key of `e`, or change it:
// the condition declares the local or refers to it. A walk that uses `this`
// checks all of its fields, so those always count.
static bool sc_cond_uses(const sc_cond_walks_t* c, const sc_entry_t* e)
{
  return (e->def == NULL) || sc_ast_set_contains(&c->used, e->def) ||
    ast_is_within(e->def, c->cond);
}

// A copy of `state` with only the keys that the condition uses.
static sc_state_t sc_cond_state(const sc_cond_walks_t* c,
  const sc_state_t* state)
{
  sc_state_t result = sc_state_empty(state->reachable);
  result.jumps_away = state->jumps_away;
  result.this_status = state->this_status;
  result.this_consume = state->this_consume;
  result.this_effect = state->this_effect;

  for(size_t i = 0; i < state->count; i++)
  {
    if(!sc_cond_uses(c, &state->entries[i]))
      continue;

    sc_state_reserve(&result, result.count + 1);
    result.entries[result.count++] = state->entries[i];
  }

  return result;
}

// Whether each key of `a` fits the one in `b` (sc_cond_walk_fits).
static bool sc_cond_keys_fit(const sc_state_t* a, const sc_state_t* b)
{
  for(size_t i = 0; i < a->count; i++)
  {
    const sc_entry_t* e = &a->entries[i];
    size_t index;

    if(!sc_state_find(b, e->def, e->path, &index))
    {
      if(!sc_entry_is_default(e))
        return false;

      continue;
    }

    const sc_entry_t* f = &b->entries[index];

    if((e->status != f->status) ||
      (e->effect.start_consumed != f->effect.start_consumed) ||
      ((e->assigned_at != NULL) != (f->assigned_at != NULL)))
      return false;
  }

  return true;
}

// Whether a walk of a condition from `prev_in` can be used for `cur`. Both are
// the `inner` of an sc_start_t, with only the keys that the condition uses. The
// states can differ in their consume records. No check in the condition depends
// on those (sc_walk_or_reuse_cond), and sc_cond_reuse takes only the effects
// from the end of the walk, which hold only the consumes that the condition
// makes. The states can come from different walks of the code around the
// condition, so equal statuses aren't enough: a loop in the condition decides
// by `start_consumed` whether its body needs a second walk
// (sc_effect_covers_consumes).
static bool sc_cond_walk_fits(const sc_state_t* prev_in,
  const sc_state_t* cur)
{
  return (prev_in->this_status == cur->this_status) &&
    (prev_in->this_effect.start_consumed == cur->this_effect.start_consumed) &&
    sc_cond_keys_fit(cur, prev_in) && sc_cond_keys_fit(prev_in, cur);
}

// The end of a walk from `inner`, the `inner` of an sc_start_t, given that a
// walk that fits (sc_cond_walk_fits) ended with `prev_end`. `prev_end` has only
// the keys that the condition uses. The walk does nothing to the others.
static sc_state_t sc_cond_reuse(const sc_state_t* prev_end,
  const sc_state_t* inner)
{
  sc_state_t effects = sc_state_clone(inner);
  effects.reachable = prev_end->reachable;
  effects.jumps_away = prev_end->jumps_away;
  effects.this_effect = prev_end->this_effect;

  for(size_t i = 0; i < prev_end->count; i++)
  {
    const sc_entry_t* e = &prev_end->entries[i];
    sc_state_entry(&effects, e->def, e->path)->effect = e->effect;
  }

  sc_state_t end = sc_state_apply(inner, &effects);
  sc_state_free(&effects);
  return end;
}

// The most walks of one condition that are kept for one context. Loops nested
// in each other's conditions need up to about as many as there are levels, if
// the conditions don't use what the loops around them change. A condition that
// needs more has walks that really differ, so it isn't worth comparing them.
#define SC_MAX_COND_WALKS 64

static bool sc_has_loop(ast_t* ast)
{
  if((ast_id(ast) == TK_WHILE) || (ast_id(ast) == TK_REPEAT))
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(sc_has_loop(child))
      return true;
  }

  return false;
}

// Walk the condition `cond` of the innermost loop from `start`, and set `end`
// as sc_walk_tracked does. `start->inner` must not be used afterwards.
//
// A loop can walk its condition several times, and each walk walks the loops in
// the condition. So for loops that are nested in each other's conditions, the
// walks double with each level. A walk is kept here, and used again for a later
// one that starts from the same state. A quiet walk reports nothing, so a walk
// that can report errors never reuses one. Reusing a walk that can report
// errors misses none, because it has reported each error at its site and key
// (sc_state_equal).
//
// The consumes in the state are all in parts outside this loop. No check in the
// condition depends on the record of such a consume, because the condition's
// own loops check only the consumes in their own parts. So states that differ
// only in those records walk the same, and so do states that differ only in
// keys that the condition doesn't use.
//
// A walk with an exit out of the condition isn't kept, because the exit adds
// its state to the frame that it reaches. While a field is consumed, the checks
// depend on assignments around the condition that aren't in the state. A query
// from the expr pass stops the walk at the node that it is about.
static bool sc_walk_or_reuse_cond(sc_ctx_t* ctx, ast_t* cond,
  sc_start_t* start, sc_state_t* end)
{
  if((ctx->query != SC_QUERY_NONE) ||
    (ctx->owned_key_count > 0) || !sc_has_loop(cond))
    return sc_walk_tracked(ctx, cond, start, NULL, NULL, end);

  pony_assert(!sc_state_has_part_deeper(&start->inner, ctx->loop_depth - 1));
  const sc_cond_walks_t* c = sc_cond_walks(ctx, cond);
  const sc_walk_cache_t* walks = &c->walks;

  if(walks->count == SC_MAX_COND_WALKS)
    return sc_walk_tracked(ctx, cond, start, NULL, NULL, end);

  sc_state_t in = sc_cond_state(c, &start->inner);

  for(size_t i = 0; i < walks->count; i++)
  {
    if(sc_cond_walk_fits(&walks->in[i], &in))
    {
      *end = sc_cond_reuse(&walks->end[i], &start->inner);
      sc_state_free(&in);
      return walks->ok[i];
    }
  }

  size_t outer_exit = ctx->outermost_exit;
  ctx->outermost_exit = ctx->frame_count;
  bool ok = sc_walk_tracked(ctx, cond, start, NULL, NULL, end);
  sc_cond_walks_t* now = sc_cond_walks(ctx, cond);

  if((ctx->outermost_exit >= ctx->frame_count) &&
    (ctx->owned_key_count == 0) && (now->walks.count < SC_MAX_COND_WALKS))
  {
    sc_state_t kept_end = sc_cond_state(now, end);
    sc_walk_cache_add(&now->walks, &in, &kept_end, ok);
  }
  else
  {
    sc_state_free(&in);
  }

  if(outer_exit < ctx->outermost_exit)
    ctx->outermost_exit = outer_exit;

  return ok;
}

// Walk a loop's condition from `state`, and set `state` to the result and `end`
// for sc_state_apply.
static bool sc_walk_loop_cond(sc_ctx_t* ctx, ast_t* cond, sc_state_t* state,
  sc_state_t* end)
{
  sc_start_t start = sc_start_empty();
  sc_start_take(&start, state);
  bool ok = sc_walk_or_reuse_cond(ctx, cond, &start, end);
  *state = sc_state_apply(&start.outer, end);
  sc_start_free(&start);
  return ok;
}

static bool sc_walk_loop_backedge_cond(sc_ctx_t* ctx, ast_t* loop_ast,
  ast_t* cond, sc_state_t* state, sc_state_t* end)
{
  ast_t* prev = ctx->rewalk_while_scope;
  ctx->rewalk_while_scope = (ast_id(loop_ast) == TK_WHILE) ? loop_ast : NULL;
  bool ok = sc_walk_loop_cond(ctx, cond, state, end);
  ctx->rewalk_while_scope = prev;
  return ok;
}

// The scope of the locals of a loop's condition `cond`. A while condition
// that isn't in parentheses has no scope of its own: its locals are in the
// loop's scope, and the condition doesn't have to reassign them.
static ast_t* sc_cond_part_scope(ast_t* loop_ast, ast_t* cond)
{
  return (ast_id(loop_ast) == TK_WHILE) ? loop_ast : cond;
}

// Check the end of a loop part, walked to `state`, and take the state out of
// the part. A part of a loop in a clause that can't run doesn't end, so its
// consumes aren't checked.
static void sc_finish_loop_part(sc_ctx_t* ctx, ast_t* loop_ast,
  ast_t* part_scope, size_t part, sc_state_t* state, bool* ok)
{
  if(!ctx->in_dead_code &&
    !sc_check_part_exit(ctx, loop_ast, part_scope, part, state))
    *ok = false;

  pony_assert((ctx->frames[ctx->frame_count - 1].kind == SC_FRAME_LOOP) &&
    (ctx->frames[ctx->frame_count - 1].loop_depth == part));
  sc_state_clamp_parts(ctx, state, part - 1, !ctx->in_dead_code,
    ctx->frame_count - 1);
}

// Walk the loop's back edges: the condition after the body ends and after a
// continue, and the body and condition again when the back edge degrades an
// outer key, unless the loop is inside such a second walk of an enclosing loop
// whose first walk failed. Where an earlier walk of the condition serves for a
// state too (sc_can_use_cond_walk), its end gives the result (sc_state_apply).
//
// `cond_entry` is the entry state of a while condition's first walk, and
// `cond_end` is the end that sc_walk_tracked gave for it. The back-edge walks
// run with `rewalk_while_scope` set to this loop, and the first walk doesn't.
// `cond_entry` and `cond_end` are NULL when the first walk can't be used: for a
// repeat, which has no earlier walk, and for a while whose condition declares a
// var without a value in the loop's own scope, where that difference can change
// the result.
// `body_exit` and the frame's continue state are already out of their parts.
static void sc_walk_loop_backedge(sc_ctx_t* ctx, ast_t* loop_ast, ast_t* body,
  ast_t* cond, ast_t* body_scope, size_t frame_idx,
  const sc_state_t* body_entry, const sc_state_t* body_exit,
  const sc_state_t* cond_entry, const sc_state_t* cond_end,
  sc_state_t* out_body_then_cond, sc_state_t* out_continue_then_cond, bool* ok)
{
  bool is_repeat = (ast_id(loop_ast) == TK_REPEAT);
  pony_assert((cond_entry == NULL) == (cond_end == NULL));
  size_t part = ctx->frames[frame_idx].loop_depth;
  ast_t* cond_scope = sc_cond_part_scope(loop_ast, cond);
  // A while's condition is walked before its body; a repeat's is first walked
  // here. A walk that repeats an earlier one still runs after the loop has
  // reported an error, so that the loop's exit state includes every path. It is
  // quiet then, because its reports would repeat or follow from that error.
  bool cond_walked = !is_repeat;
  bool was_quiet = ctx->quiet;

  ctx->frames[frame_idx].part_scope = cond_scope;

  // Normal exit from body runs cond (skips else_clause on loop exit).
  sc_state_t body_then_cond = sc_state_empty(false);
  sc_state_t new_cond_end = sc_state_empty(false);
  // The end of the walk that `body_then_cond` comes from, for sc_state_apply.
  const sc_state_t* body_cond_end = &new_cond_end;

  if(body_exit->reachable && !body_exit->jumps_away)
  {
    ctx->quiet = was_quiet || (cond_walked && !*ok);

    if((cond_entry != NULL) && sc_can_use_cond_walk(cond_entry, body_exit))
    {
      body_cond_end = cond_end;
      body_then_cond = sc_state_apply(body_exit, cond_end);
    }
    else
    {
      body_then_cond = sc_state_clone(body_exit);

      if(!sc_walk_loop_backedge_cond(ctx, loop_ast, cond, &body_then_cond,
        &new_cond_end))
        *ok = false;
    }

    sc_finish_loop_part(ctx, loop_ast, cond_scope, part, &body_then_cond, ok);
    ctx->quiet = was_quiet;
    cond_walked = true;
  }

  // continue path runs cond (enters else_clause on loop exit).
  sc_state_t continue_then_cond = sc_state_empty(false);

  if(ctx->frames[frame_idx].live.continue_state.reachable)
  {
    const sc_state_t* cont = &ctx->frames[frame_idx].live.continue_state;
    ctx->quiet = was_quiet || (cond_walked && !*ok);

    // A continue state is always live, so a body end state equal to it is
    // live too, and `body_cond_end` holds the end of the condition's walk.
    if(sc_can_use_cond_walk(body_exit, cont))
    {
      continue_then_cond = sc_state_apply(cont, body_cond_end);
    }
    else if((cond_entry != NULL) && sc_can_use_cond_walk(cond_entry, cont))
    {
      continue_then_cond = sc_state_apply(cont, cond_end);
    }
    else
    {
      continue_then_cond = sc_state_clone(cont);

      sc_state_t end;

      if(!sc_walk_loop_backedge_cond(ctx, loop_ast, cond, &continue_then_cond,
        &end))
        *ok = false;

      sc_state_free(&end);
    }

    sc_finish_loop_part(ctx, loop_ast, cond_scope, part, &continue_then_cond,
      ok);
    ctx->quiet = was_quiet;
  }

  sc_state_free(&new_cond_end);
  sc_leave_query_region(ctx, cond);

  sc_state_t b1 = sc_state_meet(&body_then_cond, &continue_then_cond);

  // The second walk below is quiet when this loop's first walk failed. A loop
  // inside that quiet walk of the body, or inside the walk of the condition
  // that follows it (`p2_cond`), doesn't walk its own body a second time. Each
  // walk of a body walks the loops inside it, so a second walk at every level
  // would double the walks with each level of nesting. The two quiet walks
  // report nothing, and their results end at `body_then_cond`, as the result
  // of the back-edge walk of the condition does. The statuses and unreported
  // depths at this loop's exits are joins over the paths that reach the exits.
  // A path that goes round an inner loop twice gives the same statuses and
  // depths there as a path that is still walked: the same path in this loop's
  // first walks, or the path through the inner loop's second iteration alone.
  //
  // A loop inside the earlier back-edge walks of the condition keeps its
  // second walk, although those walks are quiet too when this loop's first
  // walk failed. Their results go to this loop's exit without the else
  // clause, and no other walk covers the paths that go round the inner loop
  // twice and then leave this loop there. If a loop in the condition skipped
  // its second walk, a consumed read after this loop could go unreported. A
  // loop inside any other quiet walk also keeps its second walk.
  if(!ctx->in_quiet_rewalk &&
    sc_outer_state_degraded(body_scope, body_entry, &b1))
  {
    bool quiet = !*ok;
    ctx->quiet = was_quiet || quiet;
    ctx->in_quiet_rewalk = quiet;

    sc_state_t pass2 = sc_state_meet(body_entry, &b1);
    sc_reset_loop_locals(body_scope, &pass2);
    ctx->frames[frame_idx].part_scope = body_scope;

    if(!sc_walk(ctx, body, &pass2))
      *ok = false;

    sc_finish_loop_part(ctx, loop_ast, body_scope, part, &pass2, ok);

    if(!pass2.jumps_away)
    {
      sc_state_t p2_cond = sc_state_clone(&pass2);
      ctx->frames[frame_idx].part_scope = cond_scope;

      sc_state_t end;

      if(!sc_walk_loop_backedge_cond(ctx, loop_ast, cond, &p2_cond, &end))
        *ok = false;

      sc_state_free(&end);

      sc_finish_loop_part(ctx, loop_ast, cond_scope, part, &p2_cond, ok);

      if(!p2_cond.jumps_away)
        sc_accum_merge(&body_then_cond, &p2_cond);

      sc_state_free(&p2_cond);
    }

    sc_state_free(&pass2);
    ctx->in_quiet_rewalk = false;
    ctx->quiet = was_quiet;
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

  bool track_vars = sc_checks_scope_vars(ctx, ast, ast);

  if(track_vars)
    sc_push_var_scope_frame(ctx, ast, NULL);

  sc_state_t pre_loop = sc_state_clone(state);
  ctx->loop_depth++;
  size_t part = ctx->loop_depth;
  size_t frame_idx = sc_push_frame(ctx, SC_FRAME_LOOP, ast, part);
  ast_t* cond_scope = sc_cond_part_scope(ast, cond);
  ctx->frames[frame_idx].part_scope = cond_scope;
  sc_state_t after_cond = sc_state_clone(&pre_loop);
  sc_state_t cond_end;

  if(!sc_walk_loop_cond(ctx, cond, &after_cond, &cond_end))
    ok = false;

  sc_finish_loop_part(ctx, ast, cond_scope, part, &after_cond, &ok);

  ctx->frames[frame_idx].part_scope = body;
  sc_state_t body_exit = sc_state_clone(&after_cond);

  if(!body_exit.jumps_away && !sc_walk(ctx, body, &body_exit))
    ok = false;

  sc_finish_loop_part(ctx, ast, body, part, &body_exit, &ok);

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
  sc_walk_loop_backedge(ctx, ast, body, cond, body, frame_idx, &after_cond,
    &body_exit, reuse_cond ? &pre_loop : NULL,
    reuse_cond ? &cond_end : NULL, &body_then_cond, &continue_then_cond, &ok);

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
  sc_state_free(&cond_end);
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
  size_t part = ctx->loop_depth;
  size_t frame_idx = sc_push_frame(ctx, SC_FRAME_LOOP, ast, part);
  ctx->frames[frame_idx].part_scope = ast;

  sc_state_t body_exit = sc_state_clone(&pre_loop);

  if(!sc_walk(ctx, body, &body_exit))
    ok = false;

  sc_finish_loop_part(ctx, ast, ast, part, &body_exit, &ok);

  sc_state_t normal_exit;
  sc_state_t continue_then_cond;
  sc_walk_loop_backedge(ctx, ast, body, cond, ast, frame_idx, &pre_loop,
    &body_exit, NULL, NULL, &normal_exit, &continue_then_cond, &ok);

  // Pop the loop frame before walking else_clause so break/continue inside
  // else_clause targets an enclosing loop.
  sc_frame_t saved = sc_pop_frame(ctx);
  pony_assert(saved.kind == SC_FRAME_LOOP);
  ctx->loop_depth--;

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
  sc_state_free(&continue_then_cond);
  sc_state_free(&normal_exit);
  sc_state_free(&body_exit);
  sc_state_free(&pre_loop);
  sc_frame_free(&saved);
  return ok;
}

// Whether `consume`, which consumes the local `def`, consumes a direct earlier
// field or capture of an object literal or a lambda that is still being
// built, which expr/lambda.c makes a local. The consume that passes that local
// to the literal's constructor isn't one.
static bool sc_is_literal_field_consume(sc_ctx_t* ctx, ast_t* consume,
  ast_t* def)
{
  ast_t* parent = ast_parent(consume);

  return (literal_field_for_decl(ctx->opt, def) != NULL) &&
    ((parent == NULL) || !ast_has_annotation(parent,
      LITERAL_FIELD_BINDING_ANNOTATION, ctx->opt->strtab));
}

// Consume the key (def, path) at `witness`, in the loop part being walked.
static void sc_consume_key(sc_ctx_t* ctx, sc_state_t* state, ast_t* def,
  const char* path, ast_t* witness)
{
  if(ctx->loop_depth == 0)
  {
    sc_state_consume(state, def, path, witness, 0, NULL);
    return;
  }

  size_t top = ctx->frame_count - 1;
  sc_entry_t* e = sc_state_consume(state, def, path, witness, ctx->loop_depth,
    sc_loop_part_scope(ctx, top, ctx->loop_depth));
  sc_consume_check_scopes(ctx, top, e);
}

// A read of the local at `ref`. `consumed_at` is the TK_CONSUME that reads it,
// or `ref` itself for a return-position auto-consume, or NULL for a read that
// doesn't consume it.
static bool sc_walk_local(sc_ctx_t* ctx, ast_t* ref, sc_state_t* state,
  ast_t* consumed_at)
{
  ast_t* def = (ast_t*)ast_data(ref);

  if(def == NULL)
    return true;

  // The verify pass reports a use of a local inside its own initialiser.
  if(refer_in_own_initialiser(ref))
    return true;

  bool ok = sc_check_local_read(ctx, ref, def, state);

  if(ok && (consumed_at != NULL) && (ast_id(consumed_at) == TK_CONSUME))
    ok = sc_check_field_use(ctx, SC_USE_CONSUME, consumed_at, state);

  if(consumed_at != NULL)
    sc_consume_key(ctx, state, def, NULL, consumed_at);

  return ok;
}

// Walk an expression that the expr pass replaces with another one. Only a query
// meets one: before the replacement, or where a type error prevented it.
static void sc_walk_unlowered(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  pony_assert(ctx->query_node != NULL);

  switch(ast_id(ast))
  {
    case TK_DOT:
    case TK_TILDE:
    case TK_CHAIN:
      sc_walk(ctx, ast_child(ast), state);
      break;

    case TK_AS:
      sc_walk(ctx, ast_child(ast), state);

      if(!state->jumps_away)
        sc_route_error(ctx, state, false, NULL, ast, NULL);
      break;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      // Only the capture values run where the lambda is written. Each one can
      // use the captures before it.
      for(ast_t* c = ast_child(ast_childidx(ast, 4)); c != NULL;
        c = ast_sibling(c))
      {
        sc_walk(ctx, ast_childidx(c, 2), state);

        if(!state->jumps_away)
          sc_state_set(state, c, NULL, SC_DEFINED);
      }
      break;

    case TK_OBJECT:
    {
      // An actor literal's field initialisers run in its own constructor. Only
      // its consuming captures run where it is written.
      bool is_actor = object_literal_is_actor(ast);

      for(ast_t* m = ast_child(ast_childidx(ast, 2)); m != NULL;
        m = ast_sibling(m))
      {
        switch(ast_id(m))
        {
          case TK_FVAR:
          case TK_FLET:
          case TK_EMBED:
            if(!is_actor || ast_has_annotation(m, CONSUMING_CAPTURE_ANNOTATION,
              ctx->opt->strtab))
              sc_walk(ctx, ast_childidx(m, 2), state);
            break;

          default: {}
        }
      }
      break;
    }

    default: pony_assert(0);
  }
}

static bool sc_walk_node(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state);

static bool sc_walk(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  if(ctx->query_done)
    state->jumps_away = true;

  if((ast == NULL) || state->jumps_away)
    return true;

  bool entered_scope = (ctx->untyped_scope != NULL) &&
    (ast == ctx->untyped_scope) && !ctx->in_untyped_scope;

  if(entered_scope)
    ctx->in_untyped_scope = true;

  bool ok = sc_walk_node(ctx, ast, state);

  if(entered_scope)
    ctx->in_untyped_scope = false;

  return ok;
}

static bool sc_walk_node(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  if((ast != ctx->query_root) &&
    ast_has_annotation(ast, COPIED_DEFAULT_ANNOTATION, ctx->opt->strtab))
    return true;

  if((ast == ctx->query_node) && !sc_is_value_query(ctx->query))
  {
    sc_meet_query_node(ctx, state, sc_query_node_found(ctx, state));
    return true;
  }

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

    case TK_DOT:
    case TK_TILDE:
    case TK_CHAIN:
    case TK_AS:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
    case TK_OBJECT:
      sc_walk_unlowered(ctx, ast, state);
      return true;

    case TK_VAR:
    case TK_LET:
      if(!sc_is_rewalk_while_var(ctx, ast))
      {
        sc_state_set(state, ast, NULL, SC_UNDEFINED);
        sc_state_reset_subfields(state, ast, NULL);
      }
      return true;

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      return sc_walk_local(ctx, ast, state,
        ast_checkflag(ast, AST_FLAG_AUTO_CONSUMED) ? ast : NULL);

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      bool ok = sc_walk(ctx, ast_child(ast), state);

      if(state->jumps_away)
        return ok;

      ast_t* root_def = NULL;
      const char* path = NULL;

      if(sc_field_key(ctx->opt, ast, &root_def, &path) &&
        !sc_check_status_read(ctx, ast, state, root_def, path))
        return false;

      // sc_check_address checks a field whose address C gets.
      if((ast_id(ast) == TK_FVARREF) &&
        (ast_id(ast_parent(ast)) != TK_ADDRESS) &&
        !sc_check_field_use(ctx, SC_USE_READ, ast, state))
        ok = false;

      return ok;
    }

    case TK_CONSUME:
    {
      ast_t* term = unwrap_single_seq_expr(ast_childidx(ast, 1));

      if(term == NULL)
        return true;

      if(ast_id(term) == TK_THIS)
      {
        bool ok = sc_check_this_use(ctx, term, state) &&
          sc_check_field_use(ctx, SC_USE_CONSUME, ast, state);
        sc_state_consume_this(state, ast, ctx->loop_depth);
        return ok;
      }

      if((ast_id(term) == TK_VARREF) || (ast_id(term) == TK_LETREF) ||
        (ast_id(term) == TK_PARAMREF))
      {
        bool ok = sc_walk_local(ctx, term, state, ast);
        ast_t* def = (ast_t*)ast_data(term);

        if((def != NULL) && sc_is_literal_field_consume(ctx, ast, def))
          sc_own_key(ctx, state, ast, def, NULL, NULL);

        return ok;
      }

      if(ast_id(term) == TK_DOT)
      {
        sc_walk(ctx, term, state);

        if(!state->jumps_away)
        {
          ast_t* root_def = NULL;
          const char* path = NULL;

          if(sc_field_key(ctx->opt, term, &root_def, &path))
            sc_consume_key(ctx, state, root_def, path, ast);
        }

        return true;
      }

      if(ast_id(term) == TK_FVARREF)
      {
        bool ok = sc_walk(ctx, ast_child(term), state);

        if(state->jumps_away)
          return ok;

        ast_t* root_def = NULL;
        const char* path = NULL;

        // The refer pass rejects a consume of a field that isn't reached from a
        // local, a parameter or `this` (generate_multi_dot_name).
        bool keyed = sc_field_key(ctx->opt, term, &root_def, &path);
        pony_assert(keyed);

        if(!keyed)
          return ok;

        if(!sc_check_status_read(ctx, term, state, root_def, path) ||
          !sc_check_field_use(ctx, SC_USE_CONSUME, ast, state))
          ok = false;

        sc_consume_key(ctx, state, root_def, path, ast);
        sc_own_key(ctx, state, ast, root_def, path, term);
        return ok;
      }

      return sc_walk(ctx, term, state);
    }

    case TK_ASSIGN:
    {
      // The right side runs before the targets, and the targets run left to
      // right, as in codegen/genoperator.c (gen_assign and assign_tuple). If
      // the orders differ, codegen can read a variable before it is assigned or
      // after it is consumed.
      AST_GET_CHILDREN(ast, left, right);
      sc_preregister_assign_decls(ctx, left, state);
      bool ok = sc_walk(ctx, right, state);

      if((ast == ctx->query_node) && !state->jumps_away)
      {
        sc_walk_assign_lhs(ctx, ast, left, false, state);
        sc_meet_query_node(ctx, state, ctx->query_found);
        return true;
      }

      if(!state->jumps_away &&
        !sc_walk_assign_lhs(ctx, ast, left, is_result_needed(ast, ctx->opt),
          state))
        ok = false;

      sc_leave_assign(ctx, ast, state);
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

      if(!state->jumps_away)
      {
        for(ast_t* arg = ast_child(positional); arg != NULL;
          arg = ast_sibling(arg))
        {
          if(!sc_check_ffi_arg(ctx, arg, state))
            ok = false;
        }
      }

      if(!state->jumps_away && (ast_id(question) == TK_QUESTION) &&
        !sc_route_error(ctx, state, false, NULL, question, NULL))
        ok = false;

      return ok;
    }

    case TK_ERROR:
    {
      bool ok = sc_walk(ctx, ast_child(ast), state);

      if(!state->jumps_away)
      {
        bool is_explicit = !ast_has_annotation(ast,
          SYNTHETIC_AS_ERROR_ANNOTATION, ctx->opt->strtab);

        if(!sc_route_error(ctx, state, is_explicit, is_explicit ? ast : NULL,
          ast, NULL))
          ok = false;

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

        sc_return_sites_push(&returns, ast, sc_field_statuses(ctx, state));

        if(!sc_route_return(ctx, state, &returns, ast, NULL))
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
        if(!sc_route_loop_jump(ctx, state, false, has_value, ctx->loop_depth,
          ast, NULL))
          ok = false;

        state->jumps_away = true;
      }

      return ok;
    }

    case TK_CONTINUE:
    {
      bool ok = sc_route_loop_jump(ctx, state, true, false, ctx->loop_depth,
        ast, NULL);
      state->jumps_away = true;
      return ok;
    }

    case TK_SEQ:
    {
      bool ok = true;
      bool track_vars = sc_checks_scope_vars(ctx, ast, ast);

      if(track_vars)
        sc_push_var_scope_frame(ctx, ast, NULL);

      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_walk(ctx, child, state))
          ok = false;

        if(state->jumps_away)
          break;

        if(ctx->query_node != NULL)
          sc_keep_query_keys(ctx, state);
      }

      return sc_finish_var_scope(ctx, ast, NULL, track_vars, state, ok);
    }

    case TK_IF:
    {
      AST_GET_CHILDREN(ast, cond, then_clause, else_clause);
      bool track_vars = sc_checks_scope_vars(ctx, ast, ast);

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
      // sc_check_ffi_arg checks the target. A query can walk code that the expr
      // pass hasn't checked yet.
      pony_assert((ctx->query_node != NULL) || sc_is_ffi_arg_value(ast));
      return sc_walk(ctx, ast_child(ast), state);

    case TK_FUNREF:
    case TK_BEREF:
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_FUNCHAIN:
    case TK_BECHAIN:
      // Only the method of an `addressof` gets here, because sc_walk_call walks
      // a call's receiver itself. sc_check_ffi_arg checks the method, because C
      // can't call it before the FFI call starts.
      pony_assert((ctx->query_node != NULL) ||
        (ast_id(ast_parent(ast)) == TK_ADDRESS));
      return sc_walk(ctx, ast_child(method_ref_unqualified(ast)), state);

    case TK_TUPLEELEMREF:
      return sc_walk(ctx, ast_child(ast), state);

    default:
    {
      pony_assert(!is_error_point(ast));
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

// Set up `ctx` for a walk of the body of `method`, a method of the type being
// checked. Returns the state at the start of the body.
static sc_state_t sc_begin_method(sc_ctx_t* ctx, pass_opt_t* opt,
  ast_t* method)
{
  memset(ctx, 0, sizeof(sc_ctx_t));
  ctx->opt = opt;
  ctx->is_constructor = (ast_id(method) == TK_NEW);

  sc_state_t state = sc_state_empty(true);

  for(ast_t* param = ast_child(ast_childidx(method, 3)); param != NULL;
    param = ast_sibling(param))
  {
    sc_state_set(&state, param, NULL, SC_DEFINED);
  }

  if(ctx->is_constructor && (opt->check.frame->type != NULL))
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
      ctx->fields = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
      ctx->field_names = (const char**)ponyint_pool_alloc_size(
        count * sizeof(const char*));
      ctx->field_count = count;

      size_t idx = 0;

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
      {
        if((ast_id(m) == TK_FVAR) || (ast_id(m) == TK_FLET) ||
          (ast_id(m) == TK_EMBED))
        {
          const char* fname = ast_name(ast_child(m));
          ctx->fields[idx] = m;
          ctx->field_names[idx] = fname;
          sc_state_set(&state, NULL, fname, SC_UNDEFINED);
          idx++;
        }
      }
    }
  }

  return state;
}

// Set up `ctx` for a walk of a default argument, and return the state at its
// start.
static sc_state_t sc_begin_default_arg(sc_ctx_t* ctx, pass_opt_t* opt)
{
  memset(ctx, 0, sizeof(sc_ctx_t));
  ctx->opt = opt;
  return sc_state_empty(true);
}

// Whether `ast` is where a query's walk starts: the body of a method, a default
// argument, or a copy of one in a call.
static bool sc_is_walk_root(pass_opt_t* opt, ast_t* ast)
{
  if(ast_has_annotation(ast, COPIED_DEFAULT_ANNOTATION, opt->strtab))
    return true;

  ast_t* parent = ast_parent(ast);
  pony_assert(parent != NULL);

  switch(ast_id(parent))
  {
    case TK_PARAM:
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      return true;

    default:
      return false;
  }
}

// Walk the code that runs before `node` (treating untyped nodes inside
// `untyped_scope`, if non-NULL, as always skippable). When `out_found` is
// non-NULL, writes whether `query` finds what it checks for on some way to
// `node` (false where nothing can run `node`). When `out_state` is non-NULL,
// records reachability and the queried keys that are not SC_DEFINED at `node`
// in `*out_state`.
static void sc_run_query_walk(pass_opt_t* opt, ast_t* node, sc_query_t query,
  ast_t* untyped_scope, bool* out_found, sc_state_t* out_state)
{
  pony_assert((out_found != NULL) != (out_state != NULL));
  ast_t* root = node;
  // The child of `root` that holds `node`, or `root` itself.
  ast_t* statement = node;
  ast_t* region = NULL;

  while(!sc_is_walk_root(opt, root))
  {
    ast_t* parent = ast_parent(root);
    token_id id = ast_id(parent);

    if((((id == TK_TRY) || (id == TK_TRY_NO_CHECK)) &&
      (ast_childidx(parent, 2) == root)) ||
      ((id == TK_REPEAT) && (ast_childidx(parent, 1) == root)))
      region = root;

    statement = root;
    root = parent;
  }

  ast_t* method = opt->check.frame->method;
  pony_assert(method != NULL);
  sc_ctx_t ctx;
  sc_state_t state;

  if(ast_childidx(method, 7) == root)
    state = sc_begin_method(&ctx, opt, method);
  else
    state = sc_begin_default_arg(&ctx, opt);

  ctx.query = query;
  ctx.query_node = node;
  ctx.query_root = root;
  ctx.query_region = region;
  ctx.quiet = true;
  ctx.untyped_scope = untyped_scope;

  if(out_state != NULL)
  {
    *out_state = sc_state_empty(false);
    ctx.query_state = out_state;
  }

  if((query == SC_QUERY_INCOMPLETE) || (query == SC_QUERY_STAYS_INCOMPLETE))
  {
    // A field that has a value after a statement has one after each later
    // statement: a statement that leaves a field consumed is an error. So once
    // they all have one, the walk can go straight to `statement`.
    size_t defined = 0;

    for(ast_t* child = ast_child(root); child != statement;
      child = ast_sibling(child))
    {
      if(ctx.query_state == NULL)
      {
        while((defined < ctx.field_count) && (sc_state_get(&state, NULL,
          ctx.field_names[defined]) == SC_DEFINED))
          defined++;

        if(defined == ctx.field_count)
          break;
      }

      sc_walk(&ctx, child, &state);
      sc_keep_query_keys(&ctx, &state);
    }

    sc_walk(&ctx, statement, &state);
  }
  else
  {
    sc_keep_query_keys(&ctx, &state);
    sc_walk(&ctx, root, &state);
  }

  if(out_found != NULL)
    *out_found = ctx.query_found;

  sc_ctx_free(&ctx);
  sc_state_free(&state);
}

static bool sc_query_states_differ(const sc_state_t* a, const sc_state_t* b)
{
  if((a->reachable != b->reachable) || (a->count != b->count))
    return true;

  for(size_t i = 0; i < a->count; i++)
  {
    if(sc_key_cmp(a->entries[i].def, a->entries[i].path,
      b->entries[i].def, b->entries[i].path) != 0)
      return true;
  }

  return false;
}

static bool sc_run_query(pass_opt_t* opt, ast_t* node, sc_query_t query)
{
  bool found = false;
  sc_run_query_walk(opt, node, query, NULL, &found, NULL);
  return found;
}

static sc_state_t sc_run_query_state(pass_opt_t* opt, ast_t* node,
  sc_query_t query, ast_t* untyped_scope)
{
  pony_assert(untyped_scope != NULL);
  sc_state_t captured;
  sc_run_query_walk(opt, node, query, untyped_scope, NULL, &captured);
  return captured;
}

bool flow_this_incomplete(pass_opt_t* opt, ast_t* this_node)
{
  pony_assert(ast_id(this_node) == TK_THIS);

  return (ast_id(opt->check.frame->method) == TK_NEW) &&
    sc_run_query(opt, this_node, SC_QUERY_INCOMPLETE);
}

bool flow_this_may_be_complete(pass_opt_t* opt, ast_t* this_node)
{
  pony_assert(ast_id(this_node) == TK_THIS);

  return (ast_id(opt->check.frame->method) != TK_NEW) ||
    !sc_run_query(opt, this_node, SC_QUERY_STAYS_INCOMPLETE);
}

bool flow_this_completeness_may_change(pass_opt_t* opt, ast_t* this_node,
  ast_t* scope)
{
  pony_assert(ast_id(this_node) == TK_THIS);
  pony_assert(scope != NULL);

  if(ast_id(opt->check.frame->method) != TK_NEW)
    return false;

  sc_state_t skip_state = sc_run_query_state(opt, this_node,
    SC_QUERY_INCOMPLETE, scope);
  sc_state_t noskip_state = sc_run_query_state(opt, this_node,
    SC_QUERY_STAYS_INCOMPLETE, scope);
  bool differs = sc_query_states_differ(&skip_state, &noskip_state);
  sc_state_free(&skip_state);
  sc_state_free(&noskip_state);
  return differs;
}

bool flow_maybe_consumed(pass_opt_t* opt, ast_t* ref)
{
  switch(ast_id(ref))
  {
    case TK_THIS:
    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      return sc_run_query(opt, ref, SC_QUERY_CONSUMED);

    default:
      pony_assert(0);
      return false;
  }
}

// Whether `target`, or a target in it, is a `let`, a `var` or `_`.
static bool sc_declares_target(ast_t* target)
{
  switch(ast_id(target))
  {
    case TK_LET:
    case TK_VAR:
    case TK_DONTCARE:
    case TK_DONTCAREREF:
      return true;

    case TK_SEQ:
      return (ast_childcount(target) == 1) &&
        sc_declares_target(ast_child(target));

    case TK_TUPLE:
      for(ast_t* child = ast_child(target); child != NULL;
        child = ast_sibling(child))
      {
        if(sc_declares_target(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

// Whether it is clear without a walk that the key (def, path) is assigned to
// wherever `ast` ends without jumping away.
static bool sc_clearly_assigns(pass_opt_t* opt, ast_t* ast, ast_t* def,
  const char* path)
{
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return true;

  switch(ast_id(ast))
  {
    case TK_ASSIGN:
      return sc_is_target(opt, ast_child(ast), def, path);

    case TK_SEQ:
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(sc_clearly_assigns(opt, child, def, path))
          return true;
      }

      return false;

    case TK_IF:
    case TK_IFDEF:
    {
      AST_GET_CHILDREN(ast, cond, then_clause, else_clause);
      return sc_clearly_assigns(opt, else_clause, def, path) &&
        sc_clearly_assigns(opt, then_clause, def, path);
    }

    case TK_TRY:
    case TK_TRY_NO_CHECK:
    {
      AST_GET_CHILDREN(ast, body, else_clause);
      return sc_clearly_assigns(opt, else_clause, def, path) &&
        sc_clearly_assigns(opt, body, def, path);
    }

    case TK_MATCH:
    {
      AST_GET_CHILDREN(ast, operand, cases, else_clause);

      // An untyped match without an else clause may not be exhaustive.
      if((ast_id(else_clause) == TK_NONE) ?
        ((pass_id)ast_checkflag(ast, AST_FLAG_PASS_MASK) < PASS_EXPR) :
        !sc_clearly_assigns(opt, else_clause, def, path))
        return false;

      for(ast_t* the_case = ast_child(cases); the_case != NULL;
        the_case = ast_sibling(the_case))
      {
        if(!sc_clearly_assigns(opt, ast_childidx(the_case, 2), def, path))
          return false;
      }

      return true;
    }

    default:
      return false;
  }
}

// Whether a sequence around `node` clearly assigns to the key (def, path) in a
// statement before the one that holds `node`.
static bool sc_assigned_before(pass_opt_t* opt, ast_t* node, ast_t* def,
  const char* path)
{
  while(!sc_is_walk_root(opt, node))
  {
    ast_t* parent = ast_parent(node);

    if(ast_id(parent) == TK_SEQ)
    {
      for(ast_t* p = ast_child(parent); p != node; p = ast_sibling(p))
      {
        if(sc_clearly_assigns(opt, p, def, path))
          return true;
      }
    }

    node = parent;
  }

  return false;
}

// Whether it is clear without a walk that every target in `target`, the left
// side of `assign`, has a value. Nothing may consume the target. If it can
// start without a value, a statement that always runs first must assign to it.
static bool sc_clearly_has_value(pass_opt_t* opt, ast_t* assign, ast_t* target)
{
  switch(ast_id(target))
  {
    case TK_SEQ:
      return (ast_childcount(target) == 1) &&
        sc_clearly_has_value(opt, assign, ast_child(target));

    case TK_TUPLE:
      for(ast_t* child = ast_child(target); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_clearly_has_value(opt, assign, child))
          return false;
      }

      return true;

    case TK_VARREF:
    {
      ast_t* def = (ast_t*)ast_data(target);
      return (def != NULL) && !ast_checkflag(def, AST_FLAG_CONSUMED) &&
        sc_assigned_before(opt, assign, def, NULL);
    }

    case TK_DOT:
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* def = NULL;
      const char* path = NULL;

      if(!sc_field_key(opt, target, &def, &path))
        return ast_id(target) != TK_DOT;

      ast_t* method = opt->check.frame->method;

      if(ast_checkflag((def != NULL) ? def : method, AST_FLAG_CONSUMED))
        return false;

      // Only a field of a constructor's `this` starts without a value.
      return (def != NULL) || (ast_id(method) != TK_NEW) ||
        sc_assigned_before(opt, assign, def, path);
    }

    default:
      return false;
  }
}

bool flow_has_previous_value(pass_opt_t* opt, ast_t* assign)
{
  pony_assert(ast_id(assign) == TK_ASSIGN);
  ast_t* left = ast_child(assign);

  if(sc_declares_target(left))
    return false;

  // A walk for each assignment would make the time to check a long method
  // quadratic.
  return sc_clearly_has_value(opt, assign, left) ||
    !sc_run_query(opt, assign, SC_QUERY_NO_VALUE);
}

bool flow_previous_value_may_change(pass_opt_t* opt, ast_t* assign,
  ast_t* scope)
{
  pony_assert(ast_id(assign) == TK_ASSIGN);
  pony_assert(scope != NULL);
  ast_t* left = ast_child(assign);

  if(sc_declares_target(left) || sc_clearly_has_value(opt, assign, left))
    return false;

  sc_state_t skip_state = sc_run_query_state(opt, assign,
    SC_QUERY_MAY_HAVE_NO_VALUE, scope);
  sc_state_t noskip_state = sc_run_query_state(opt, assign, SC_QUERY_NO_VALUE,
    scope);
  bool differs = sc_query_states_differ(&skip_state, &noskip_state);
  sc_state_free(&skip_state);
  sc_state_free(&noskip_state);
  return differs;
}

bool flow_is_untyped_skippable(pass_opt_t* opt, ast_t* ast)
{
  if((pass_id)ast_checkflag(ast, AST_FLAG_PASS_MASK) >= PASS_EXPR)
    return false;

  if(ast_id(ast) == TK_MATCH)
    return (ast_id(ast_childidx(ast, 2)) == TK_NONE) &&
      !match_is_exhaustive_query(opt, ast);

  if((ast_id(ast) == TK_CALL) &&
    ast_has_annotation(ast, INFIX_BINOP_ANNOTATION, opt->strtab))
  {
    ast_t* lhs = ast_child(ast);
    return (ast_id(lhs) == TK_DOT) &&
      can_short_circuit(ast_name(ast_childidx(lhs, 1)));
  }

  return false;
}

static bool sc_path_is_prefix(const char* prefix, const char* path)
{
  if((prefix == NULL) || (prefix == path))
    return true;

  if(path == NULL)
    return false;

  size_t prefix_len = strlen(prefix);
  return (strncmp(path, prefix, prefix_len) == 0) && (path[prefix_len] == '.');
}

static bool sc_lhs_has_tracked_key(pass_opt_t* opt, ast_t* lhs)
{
  switch(ast_id(lhs))
  {
    case TK_SEQ:
      return (ast_childcount(lhs) == 1) &&
        sc_lhs_has_tracked_key(opt, ast_child(lhs));

    case TK_TUPLE:
      for(ast_t* child = ast_child(lhs); child != NULL;
        child = ast_sibling(child))
      {
        if(sc_lhs_has_tracked_key(opt, child))
          return true;
      }

      return false;

    case TK_VARREF:
      return ast_data(lhs) != NULL;

    case TK_DOT:
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* def = NULL;
      const char* path = NULL;
      return sc_field_key(opt, lhs, &def, &path);
    }

    default:
      return false;
  }
}

static bool sc_key_affects_lhs(pass_opt_t* opt, ast_t* lhs, ast_t* def,
  const char* path)
{
  switch(ast_id(lhs))
  {
    case TK_SEQ:
      return (ast_childcount(lhs) == 1) &&
        sc_key_affects_lhs(opt, ast_child(lhs), def, path);

    case TK_TUPLE:
      for(ast_t* child = ast_child(lhs); child != NULL;
        child = ast_sibling(child))
      {
        if(sc_key_affects_lhs(opt, child, def, path))
          return true;
      }

      return false;

    case TK_VARREF:
      return (def != NULL) && (def == (ast_t*)ast_data(lhs)) && (path == NULL);

    case TK_DOT:
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* q_def = NULL;
      const char* q_path = NULL;
      return sc_field_key(opt, lhs, &q_def, &q_path) &&
        (def == q_def) && sc_path_is_prefix(path, q_path);
    }

    default:
      return false;
  }
}

static bool sc_write_target_affects(pass_opt_t* opt, ast_t* write_target,
  ast_t* query_lhs, const sc_state_t* incomplete_fields)
{
  switch(ast_id(write_target))
  {
    case TK_SEQ:
      return (ast_childcount(write_target) == 1) &&
        sc_write_target_affects(opt, ast_child(write_target), query_lhs,
          incomplete_fields);

    case TK_TUPLE:
      for(ast_t* child = ast_child(write_target); child != NULL;
        child = ast_sibling(child))
      {
        if(sc_write_target_affects(opt, child, query_lhs, incomplete_fields))
          return true;
      }

      return false;

    case TK_VARREF:
    {
      ast_t* def = (ast_t*)ast_data(write_target);
      return (def != NULL) && (query_lhs != NULL) &&
        sc_key_affects_lhs(opt, query_lhs, def, NULL);
    }

    case TK_DOT:
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* def = NULL;
      const char* path = NULL;

      if(!sc_field_key(opt, write_target, &def, &path))
        return false;

      if(query_lhs == NULL)
      {
        if(def != NULL)
          return false;

        if(incomplete_fields == NULL)
          return strchr(path, '.') == NULL;

        size_t idx = 0;
        return sc_state_find(incomplete_fields, NULL, path, &idx);
      }

      return sc_key_affects_lhs(opt, query_lhs, def, path);
    }

    default:
      return false;
  }
}

// `query_lhs` is an assignment's left-hand side, or NULL to check constructor
// `this` completeness (matching any direct field when `incomplete_fields` is
// NULL, or only fields listed in `incomplete_fields`).
static bool sc_untyped_skippable_affects(pass_opt_t* opt, ast_t* ast,
  ast_t* query_lhs, const sc_state_t* incomplete_fields, bool in_skippable,
  size_t loop_depth, size_t try_depth)
{
  pony_assert((query_lhs == NULL) || (incomplete_fields == NULL));

  if(ast == NULL)
    return false;

  if(ast_has_annotation(ast, COPIED_DEFAULT_ANNOTATION, opt->strtab))
    return false;

  // An enclosing untyped `and`, `or`, or `match` can still skip an
  // already-visited child.
  if(!in_skippable && expr_visit_done(ast))
    return false;

  token_id id = ast_id(ast);

  if(!in_skippable && flow_is_untyped_skippable(opt, ast))
  {
    if(id == TK_CALL)
    {
      return sc_untyped_skippable_affects(opt, ast_child(ast_child(ast)),
          query_lhs, incomplete_fields, false, 0, 0) ||
        sc_untyped_skippable_affects(opt, ast_childidx(ast, 1), query_lhs,
          incomplete_fields, true, 0, 0);
    }

    pony_assert(id == TK_MATCH);
    return sc_untyped_skippable_affects(opt, ast_child(ast), query_lhs,
        incomplete_fields, false, 0, 0) ||
      sc_untyped_skippable_affects(opt, ast_childidx(ast, 1), query_lhs,
        incomplete_fields, true, 0, 0);
  }

  if(in_skippable)
  {
    switch(id)
    {
      case TK_ERROR:
        if(try_depth == 0)
          return true;
        break;

      case TK_RETURN:
      case TK_COMPILE_ERROR:
        return true;

      case TK_BREAK:
      case TK_CONTINUE:
        if(loop_depth == 0)
          return true;
        break;

      case TK_ASSIGN:
        if(sc_write_target_affects(opt, ast_child(ast), query_lhs,
          incomplete_fields))
          return true;
        break;

      default:
        break;
    }
  }

  switch(id)
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return false;

    case TK_LAMBDA:
    case TK_BARELAMBDA:
      return sc_untyped_skippable_affects(opt, ast_childidx(ast, 4), query_lhs,
        incomplete_fields, in_skippable, loop_depth, try_depth);

    case TK_OBJECT:
    {
      if(object_literal_is_actor(ast))
        return false;

      for(ast_t* m = ast_child(ast_childidx(ast, 2)); m != NULL;
        m = ast_sibling(m))
      {
        if((ast_id(m) == TK_FVAR) || (ast_id(m) == TK_FLET) ||
          (ast_id(m) == TK_EMBED))
        {
          if(sc_untyped_skippable_affects(opt, ast_childidx(m, 2), query_lhs,
            incomplete_fields, in_skippable, loop_depth, try_depth))
            return true;
        }
      }

      return false;
    }

    case TK_WHILE:
    case TK_REPEAT:
      if(in_skippable)
      {
        AST_GET_CHILDREN(ast, first, second, else_clause);
        return sc_untyped_skippable_affects(opt, first, query_lhs,
            incomplete_fields, true, loop_depth + 1, try_depth) ||
          sc_untyped_skippable_affects(opt, second, query_lhs,
            incomplete_fields, true, loop_depth + 1, try_depth) ||
          sc_untyped_skippable_affects(opt, else_clause, query_lhs,
            incomplete_fields, true, loop_depth, try_depth);
      }
      break;

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      if(in_skippable)
      {
        AST_GET_CHILDREN(ast, body, else_clause, then_clause);
        return sc_untyped_skippable_affects(opt, body, query_lhs,
            incomplete_fields, true, loop_depth, try_depth + 1) ||
          sc_untyped_skippable_affects(opt, else_clause, query_lhs,
            incomplete_fields, true, loop_depth, try_depth) ||
          sc_untyped_skippable_affects(opt, then_clause, query_lhs,
            incomplete_fields, true, loop_depth, try_depth);
      }
      break;

    default:
      break;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(sc_untyped_skippable_affects(opt, child, query_lhs, incomplete_fields,
      in_skippable, loop_depth, try_depth))
      return true;
  }

  return false;
}

bool flow_untyped_skippable_affects_this(pass_opt_t* opt, ast_t* earlier,
  ast_t* this_node)
{
  pony_assert(ast_id(this_node) == TK_THIS);
  ast_t* method = opt->check.frame->method;

  if((earlier == NULL) || (method == NULL) || (ast_id(method) != TK_NEW))
    return false;

  if(!sc_untyped_skippable_affects(opt, earlier, NULL, NULL, false, 0, 0))
    return false;

  sc_state_t incomplete_fields;
  sc_run_query_walk(opt, this_node, SC_QUERY_INCOMPLETE, NULL, NULL,
    &incomplete_fields);
  bool affects = incomplete_fields.reachable &&
    (incomplete_fields.count > 0) &&
    sc_untyped_skippable_affects(opt, earlier, NULL, &incomplete_fields,
      false, 0, 0);
  sc_state_free(&incomplete_fields);
  return affects;
}

bool flow_untyped_skippable_affects_assign(pass_opt_t* opt, ast_t* earlier,
  ast_t* assign)
{
  pony_assert(ast_id(assign) == TK_ASSIGN);

  if(earlier == NULL)
    return false;

  ast_t* left = ast_child(assign);

  if(sc_declares_target(left) || sc_clearly_has_value(opt, assign, left) ||
    !sc_lhs_has_tracked_key(opt, left))
    return false;

  return sc_untyped_skippable_affects(opt, earlier, left, NULL, false, 0, 0) &&
    sc_run_query(opt, assign, SC_QUERY_MAY_HAVE_NO_VALUE);
}

bool verify_short_circuit_fun(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_FUN) || (ast_id(ast) == TK_BE) ||
    (ast_id(ast) == TK_NEW));
  ast_t* body = ast_childidx(ast, 7);

  sc_ctx_t ctx;
  sc_state_t state = sc_begin_method(&ctx, opt, ast);

  bool track_vars = ast_has_scope(ast) && (ast_id(body) != TK_NONE) &&
    sc_has_uninit_var_within(ast, body);

  if(track_vars)
    sc_push_var_scope_frame(&ctx, ast, body);

  bool ok = sc_walk(&ctx, body, &state);
  ok = sc_finish_var_scope(&ctx, ast, body, track_vars, &state, ok);

  if(ok && !state.jumps_away)
  {
    if(!sc_check_constructor_fields(&ctx, &state, ast))
      ok = false;
  }

  // The answer of flow_this_incomplete can differ from this walk after an
  // error, such as a field that a loop leaves consumed.
  if(ok)
  {
    for(size_t i = 0; i < ctx.incomplete_this.count; i++)
    {
      ast_t* this_node = ctx.incomplete_this.items[i];

      if(ast_checkflag(this_node, AST_FLAG_ASSUMED_COMPLETE))
      {
        ast_error(opt->check.errors, this_node,
          "can't use 'this' as %s here, because some field may not be defined",
          ast_print_type(ast_type(this_node), opt->strtab));
        ast_error_continue(opt->check.errors, this_node,
          "until all fields are defined, 'this' is a tag");
      } else {
        ast_error(opt->check.errors, this_node,
          "internal error: 'this' was checked as if all fields were defined, "
          "but some field may not be");
      }

      ok = false;
    }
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
  sc_state_t state = sc_begin_default_arg(&ctx, opt);
  bool ok = sc_walk(&ctx, def_arg, &state);

  pony_assert(ctx.frame_count == 0);
  pony_assert(ctx.loop_depth == 0);

  sc_ctx_free(&ctx);
  sc_state_free(&state);
  return ok;
}
