#ifndef sched_scheduler_h
#define sched_scheduler_h

#ifndef __cplusplus
#  include <stdalign.h>
#endif
#include "mpmcq.h"

typedef struct scheduler_t scheduler_t;

#include "../actor/messageq.h"
#include "../gc/gc.h"
#include "../pony.h"
#include <platform.h>
#include "mutemap.h"
#include "wake.h"

#define PONY_KQUEUE_SCHEDULER_INDEX        -10
#define PONY_SOCK_NOTIFY_SCHEDULER_INDEX   -11
#define PONY_EPOLL_SCHEDULER_INDEX         -12
#define PONY_UNKNOWN_SCHEDULER_INDEX -1

// the `-999` constant is the same value that is hardcoded in `actor_pinning.pony`
// in the `actor_pinning` module
#define PONY_PINNED_ACTOR_THREAD_INDEX -999

PONY_EXTERN_C_BEGIN

typedef void (*trace_object_fn)(pony_ctx_t* ctx, void* p, pony_type_t* t,
  int mutability);

typedef void (*trace_actor_fn)(pony_ctx_t* ctx, pony_actor_t* actor);

typedef void (*trace_walk_fn)(pony_ctx_t* ctx, void* box, pony_trace_fn walk);

// The number of entries in pony_ctx_t's box_cache, a power of two.
#define PONY_BOX_CACHE_BITS 4
#define PONY_BOX_CACHE_SIZE (1 << PONY_BOX_CACHE_BITS)

typedef struct box_cache_entry_t
{
  void* box;
  void* key;
} box_cache_entry_t;

typedef enum
{
  SCHED_BLOCK = 20,
  SCHED_UNBLOCK = 21,
  SCHED_CNF = 30,
  SCHED_ACK,
  SCHED_TERMINATE = 40,
  SCHED_UNMUTE_ACTOR = 50,
  SCHED_NOISY_ASIO = 51,
  SCHED_UNNOISY_ASIO = 52,
  SCHED_ACTIVATE = 53,
  SCHED_TRACING_ENABLE = 54,
  SCHED_TRACING_DISABLE = 55,
  SCHED_TRACING_SET = 56,
  SCHED_TRACING_UPDATE = 57
} sched_msg_t;

typedef struct schedulerstats_t
{
  // includes memory for mutemap stuff only
  int64_t mem_used;
  int64_t mem_allocated;
  // includes memory for actor structs (`pony_actor_t`)
  // and memory for acquire/release message contents (i.e. `actormap`s)
  int64_t mem_used_actors;
  int64_t mem_allocated_actors;
  size_t created_actors_counter;
  size_t destroyed_actors_counter;
  size_t actor_app_cpu;
  size_t actor_gc_mark_cpu;
  size_t actor_gc_sweep_cpu;
  size_t actor_system_cpu;
  size_t msg_cpu;
  size_t misc_cpu;
#ifdef USE_RUNTIMESTATS_MESSAGES
  // includes memory for messages only
  int64_t mem_used_inflight_messages;
  int64_t mem_allocated_inflight_messages;
  int64_t num_inflight_messages;
#endif
} schedulerstats_t;

typedef struct pony_ctx_t
{
  scheduler_t* scheduler;
  pony_actor_t* current;
  trace_object_fn trace_object;
  // Used in place of trace_object for a type with PONY_EMBED_ROUTED; set and
  // cleared with it.
  trace_object_fn trace_routed;
  trace_actor_fn trace_actor;
  // Runs a walk function over a boxed tuple, unless this trace has done that
  // often enough (see ponyint_trace_tuple); set and cleared with trace_object.
  trace_walk_fn trace_walk;
  // Temporary stack for GC tracing; empty when GC not running
  gcstack_t* stack;
  // Temporary storage for acquiring actors/objects for GC;
  // empty when GC not running
  actormap_t acquire;
  // Destination of the message currently being traced for send. Set from the
  // destination argument of pony_gc_send (and pony_send_next, per message, when
  // the message-merge optimiser folds several sends into one trace round) and
  // cleared by pony_send_done. Lets the send-trace recognise a self-send
  // (msg_target == current) and pin the traced objects against the local GC
  // sweep while they sit in this actor's own queue, so weighted reference
  // counting amortises the owner acquire instead of re-borrowing every
  // round-trip.
  pony_actor_t* msg_target;
  // A collection during the running behavior reclaimed storage but left
  // finalisers and ORCA releases for the collection at its boundary, so that
  // collection must run whatever the heap's size.
  bool collected_locally;
  // If this isn't 0, a collection during the running behavior was refused
  // because a frame couldn't be traced. Then no poll starts another one until
  // heap.used is more than this, and some polls wait longer. See must_wait in
  // gc/marklocal.c.
  size_t gc_retry_above;
  // The stack address of the poll that started the last such collection.
  uintptr_t gc_refused_at;
  // The address in this thread's stack below which a recursive call that needs
  // a stack frame doesn't collect. See ponyint_gc_has_stack.
  uintptr_t gc_stack_limit;
#ifdef USE_RUNTIMESTATS
  uint64_t last_tsc;
  schedulerstats_t schedulerstats;
#endif
  // The visits a trace recorded, by address and type. Empty between traces.
  gc_visitset_t visits;
  // The walk that a mark on a boxed tuple stands for in this collection. See
  // ponyint_gc_markwalktuple.
  pony_trace_fn marked_walk;
  // Recent (box, key) pairs that ponyint_trace_box visited in this trace,
  // indexed by a hash of the pair, and whether any entry is set. Empty
  // between traces.
  bool box_cache_used;
  box_cache_entry_t box_cache[PONY_BOX_CACHE_SIZE];
} pony_ctx_t;

/// A scheduler's state for asking marked schedulers again (see poked_map).
typedef struct sched_reask_t
{
  /// The sched_clock value at the last re-ask.
  uint64_t tsc;

  /// The index after the last scheduler asked again, so successive re-asks
  /// go round the marked schedulers in turn.
  uint32_t cursor;

  /// The scheduler this thread asked last, or -1.
  int32_t last_target;

  /// Set when the scheduler this thread asked last sends an unblock
  /// broadcast while marked; the next re-ask then skips the interval. Any
  /// pick clears it.
  bool skip_interval;
} sched_reask_t;

struct scheduler_t
{
  // These are rarely changed.
  pony_thread_id_t tid;
  int32_t index;
  uint32_t cpu;
  uint32_t node;
  bool terminate;
  bool asio_stoppable;
  int32_t asio_noisy;

  // These are changed primarily by the owning scheduler thread.
  alignas(64) struct scheduler_t* last_victim;

  /// This thread has broadcast SCHED_BLOCK and has not taken work in
  /// hand since. The latch persists across activations that find
  /// nothing: only work in hand sends SCHED_UNBLOCK and clears it.
  bool blocked;

  /// A SCHED_ACTIVATE arrived. Consumed by the passive visit; cleared
  /// unread while active, so a stale request cannot ride into a later
  /// passive stretch.
  bool activate_requested;

  /// Which schedulers are blocked, one bit per scheduler, maintained
  /// by this thread alone from the block/unblock broadcasts it reads.
  uint64_t* blocked_map;

  /// Which schedulers this thread has sent SCHED_ACTIVATE to and has not
  /// seen an unblock broadcast from since, one bit per scheduler. A
  /// scheduler with its bit set is marked.
  uint64_t* poked_map;

  /// This thread's state for asking marked schedulers again.
  sched_reask_t reask;

  /// Nanoseconds this thread has paused between passive visits since it
  /// last started looking for work (called steal), and that count when it
  /// last returned idle memory.
  uint64_t idle_ns;
  uint64_t idle_returned_ns;

  pony_ctx_t ctx;
  uint32_t block_count;
  int32_t ack_token;
  uint32_t ack_count;
  /// Scheduler 0 only: true while the current round has sent CNF to the
  /// pinned actor thread alone and no ACK from it has been read. Cleared when
  /// the round's token changes.
  bool cnf_waits_for_pinned;
  mutemap_t mute_mapping;

  // These are accessed by other scheduler threads. The mpmcq_t is aligned.
  mpmcq_t q;
  messageq_t mq;

  /// What this thread sleeps on between visits; ponyint_wake ends the sleep.
  ponyint_wake_t wake;
};

// The thread suspend threshold in ms. Each bound is a bare decimal literal,
// because start.c spells it in error messages with OPT_STRINGIFY.
#define SUSPEND_THRESHOLD_MIN 1
#define SUSPEND_THRESHOLD_MAX 1000

pony_ctx_t* ponyint_sched_init(uint32_t threads, bool noyield, bool nopin,
  bool pinasio, bool pinpat, uint32_t min_threads, uint32_t thread_suspend_threshold,
  uint32_t stats_interval, bool pin_tracing_thread
#if defined(USE_SYSTEMATIC_TESTING)
  , uint64_t systematic_testing_seed);
#else
  );
#endif

// Convert a runtime-stats print interval in seconds to ponyint_cpu_tick()
// cycles. Exposed (rather than inlined into ponyint_sched_init) so the
// width-sensitive conversion can be unit-tested.
uint64_t ponyint_sched_stats_interval_cycles(uint32_t interval_seconds);

// How long a scheduler waits between two re-asks unless skip_interval is
// set, for a suspend threshold in sched_clock units.
uint64_t ponyint_sched_reask_interval(uint64_t suspend_threshold);

// Picks the scheduler to send SCHED_ACTIVATE, or returns -1. Each map is
// `words` 64-bit words, one bit per scheduler; only schedulers at or above
// `min_index`, other than `self`, are candidates. When `min_index` is 0,
// scheduler 0 is left out while `asio_noisy` is clear, and while it is set
// counts as blocked at each step below, but only when no other scheduler
// is a candidate at that step; once asked it stays marked until it
// unblocks. A blocked scheduler not marked in `poked` comes first, lowest
// index first. Otherwise, if
// `allow_reask` is set, a blocked, marked scheduler is picked again, the
// first at or after `reask->cursor` and wrapping, when
// `reask->skip_interval` is set or at least `interval` has passed since
// `reask->tsc`. `clock` is read only when such a scheduler exists. Every
// pick sets `reask->last_target` and clears `reask->skip_interval`; only a
// re-ask changes `reask->tsc` and `reask->cursor`.
int32_t ponyint_sched_pick_activation(const uint64_t* blocked,
  const uint64_t* poked, size_t words, uint32_t self, uint32_t min_index,
  bool asio_noisy, bool allow_reask, sched_reask_t* reask, uint64_t interval,
  uint64_t (*clock)(void));

// Records a SCHED_UNBLOCK from scheduler `from` in this scheduler's maps:
// `from` is no longer blocked or marked. If `from` was marked and is the
// scheduler this one asked last, the next re-ask skips the interval.
void ponyint_sched_note_unblock(uint64_t* blocked, uint64_t* poked,
  sched_reask_t* reask, uint32_t from);

bool ponyint_sched_start();

void ponyint_sched_add(pony_ctx_t* ctx, pony_actor_t* actor);

void ponyint_sched_add_inject(pony_actor_t* actor);

void ponyint_sched_mute(pony_ctx_t* ctx, pony_actor_t* sender, pony_actor_t* recv);

void ponyint_sched_start_global_unmute(uint32_t from, pony_actor_t* actor);

bool ponyint_sched_unmute_senders(pony_ctx_t* ctx, pony_actor_t* actor);

typedef struct pony_msg_u64_t
{
  pony_msg_t msg;
  uint64_t value;
} pony_msg_u64_t;

void ponyint_sched_broadcast_tracing_update(uint64_t bitmask);
void ponyint_sched_send_tracing_to_master(sched_msg_t op,
  uint64_t categories);

PONY_API uint32_t pony_active_schedulers();

PONY_API int32_t pony_scheduler_index();

/// The actor running on this thread, or NULL when the thread has no runtime
/// context or no actor is running on it.
pony_actor_t* ponyint_sched_current_actor();

PONY_API schedulerstats_t* pony_scheduler_stats();

/** Create a pony_ctx_t for a thread that the runtime uses but that is not a
 * normal scheduler thread, such as the ASIO thread or the thread that
 * bootstraps the runtime. Do this before the thread calls pony_ctx() or runs
 * any Pony code. It is safe, but unnecessary, to call it more than once on the
 * same thread.
 */
void ponyint_register_thread();

/** Release the pony_ctx_t that ponyint_register_thread() created for a thread, as
 * that thread shuts down. Only call this on a thread that was registered with
 * ponyint_register_thread(); never on a scheduler thread.
 */
void ponyint_unregister_thread();

void ponyint_register_asio_thread();

/** Mark asio as being noisy
 */
void ponyint_sched_noisy_asio(int32_t from);

/** Mark asio as not being noisy
 */
void ponyint_sched_unnoisy_asio(int32_t from);

// Ask scheduler 0 to go active if every scheduler is passive. Advisory:
// a stale gauge read in either direction is caught by the passive
// visits' inject pops.
void ponyint_sched_activate_if_all_passive(int32_t from);

#ifdef USE_RUNTIMESTATS
bool ponyint_sched_print_stats();

uint64_t ponyint_sched_cpu_used(pony_ctx_t* ctx);

/** Get the static memory used by the scheduler subsystem.
 */
size_t ponyint_sched_static_mem_size();

/** Get the static memory allocated by the scheduler subsystem.
 */
size_t ponyint_sched_static_alloc_size();

/** Get the total memory used by a scheduler thread.
 */
size_t ponyint_sched_total_mem_size(pony_ctx_t* ctx);

/** Get the total memory allocated by a scheduler thread.
 */
size_t ponyint_sched_total_alloc_size(pony_ctx_t* ctx);
#endif

PONY_EXTERN_C_END

#endif
