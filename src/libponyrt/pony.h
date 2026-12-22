#ifndef pony_pony_h
#define pony_pony_h

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include <pony/detail/atomics.h>

#if defined(__cplusplus)
extern "C" {
#endif

#if defined(_MSC_VER)
#  define ATTRIBUTE_MALLOC __declspec(restrict)
#  define PONY_NOINLINE __declspec(noinline)
#  define PONY_API __declspec(dllexport)
#else
#  define ATTRIBUTE_MALLOC __attribute__((malloc))
#  define PONY_NOINLINE __attribute__((noinline))
#  if defined(_WIN32)
#    define PONY_API __attribute__((dllexport))
#  else
#    define PONY_API __attribute__((visibility("default")))
#  endif
#endif

/** Opaque definition of an actor.
 *
 * The internals of an actor aren't visible to the programmer.
 */
typedef struct pony_actor_t pony_actor_t;

/** Opaque definition of a context.
 *
 * The internals of a context aren't visible to the programmer.
 */
typedef struct pony_ctx_t pony_ctx_t;

/** Message header.
 *
 * This must be the first field in any message structure. The ID is used for
 * dispatch. The index is a pool allocator index and is used for freeing the
 * message. The next pointer should not be read or set.
 */
typedef struct pony_msg_t pony_msg_t;

struct pony_msg_t
{
  uint32_t index;
  uint32_t id;
  PONY_ATOMIC(pony_msg_t*) next;
};

/// Convenience message for sending an integer.
typedef struct pony_msgi_t
{
  pony_msg_t msg;
  intptr_t i;
} pony_msgi_t;

/// Convenience message for sending a pointer.
typedef struct pony_msgp_t
{
  pony_msg_t msg;
  void* p;
} pony_msgp_t;

/** Trace function.
 *
 * Each type supplies a trace function. It is invoked with the currently
 * executing context and the object being traced.
 *
 * A trace function must not raise errors.
 */
typedef void (*pony_trace_fn)(pony_ctx_t* ctx, void* p);

/** Dispatch function.
 *
 * Each actor has a dispatch function that is invoked when the actor handles
 * a message.
 *
 * A dispatch function must not raise errors.
 */
typedef void (*pony_dispatch_fn)(pony_ctx_t* ctx, pony_actor_t* actor,
  pony_msg_t* m);

/** Behavior name function.
 *
 * Each actor has a behavior name function that translates a message id for an
 * actor to a string behavior name that will run for that message.
 */
typedef char* (*pony_behavior_name_fn)(uint32_t id);

/** Finaliser.
 *
 * An actor or object can supply a finaliser, which is called before it is
 * collected.
 *
 * A finaliser must not raise errors.
 */
typedef void (*pony_final_fn)(void* p);

/// Describes a type to the runtime.
typedef const struct _pony_type_t
{
  uint32_t id;
  uint32_t size;
  uint32_t field_count;
  uint32_t field_offset;
  // For a primitive other than a machine word, its instance (for a bare
  // lambda, its function). For a struct, the type of the embedded field with a
  // non-zero size at the struct's start, if there is one: the two objects share
  // an address. Otherwise NULL.
  void* instance;
  char* name;
  pony_behavior_name_fn get_behavior_name;
  pony_trace_fn trace;
  pony_dispatch_fn dispatch;
  pony_final_fn final;
  // The id of the type's _event_notify behaviour, or (uint32_t)-1 when it has
  // none. A message with this id is an asio notification.
  uint32_t event_notify;
  bool might_reference_actor;
  // Flags that only the compiler and the runtime use.
  uint8_t embed_flags;
  uintptr_t** traits;
  void* fields;
  void* vtable;
} pony_type_t;

/** Language feature initialiser.
 *
 * Contains initialisers for the various language features initialised by
 * the pony_start() function.
 */
typedef struct pony_language_features_init_t
{
  /// Network-related initialisers.
  bool init_network;
} pony_language_features_init_t;

/// The currently executing context.
PONY_API pony_ctx_t* pony_ctx();

/** Create a new actor.
 *
 * When an actor is created, the type is set. This specifies the trace function
 * for the actor's data, the message type function that indicates what messages
 * and arguments an actor is able to receive, and the dispatch function that
 * handles received messages.
 */
PONY_API ATTRIBUTE_MALLOC pony_actor_t* pony_create(pony_ctx_t* ctx,
  pony_type_t* type, bool orphaned);

/// Allocate a message and set up the header. The index is a POOL_INDEX.
PONY_API pony_msg_t* pony_alloc_msg(uint32_t index, uint32_t id);

/** Send a chain of messages to an actor.
 *
 * The first and last messages must either be the same message or the two ends
 * of a chain built with calls to pony_chain.
 *
 * has_app_msg should be true if there are application messages in the chain.
 */
PONY_API void pony_sendv(pony_ctx_t* ctx, pony_actor_t* to, pony_msg_t* first,
  pony_msg_t* last, bool has_app_msg);

/** Single producer version of pony_sendv.
 *
 * This is a more efficient version of pony_sendv in the single producer case.
 * This is unsafe to use with multiple producers, only use this function when
 * you know nobody else will try to send a message to the actor at the same
 * time. This includes messages sent by ASIO event notifiers.
 *
 * The first and last messages must either be the same message or the two ends
 * of a chain built with calls to pony_chain.
 *
 * has_app_msg should be true if there are application messages in the chain.
 */
PONY_API void pony_sendv_single(pony_ctx_t* ctx, pony_actor_t* to,
  pony_msg_t* first, pony_msg_t* last, bool has_app_msg);

/** Chain two messages together.
 *
 * Make a link in a chain of messages in preparation for a subsequent call to
 * pony_sendv with the completed chain. prev will appear before next in the
 * delivery order.
 *
 * prev must either be an unchained message or the end of an existing chain.
 * next must either be an unchained message or the start of an existing chain.
 */
PONY_API void pony_chain(pony_msg_t* prev, pony_msg_t* next);

/** Allocate memory on the current actor's heap.
 *
 * This is garbage collected memory. This can only be done while an actor is
 * handling a message, so that there is a current actor.
 */
PONY_API ATTRIBUTE_MALLOC void* pony_alloc(pony_ctx_t* ctx, size_t size);

/// Allocate using a HEAP_INDEX instead of a size in bytes.
PONY_API ATTRIBUTE_MALLOC void* pony_alloc_small(pony_ctx_t* ctx, uint32_t sizeclass);

/// Allocate when we know it's larger than HEAP_MAX.
PONY_API ATTRIBUTE_MALLOC void* pony_alloc_large(pony_ctx_t* ctx, size_t size);

/** Allocate a struct that starts with an embedded field with a non-zero size.
 *
 * Use pony_alloc_small_shared_start in place of pony_alloc_small for such a
 * struct, and pony_alloc_large_shared_start in place of pony_alloc_large. The
 * struct must not need a finaliser. A struct allocated any other way can have
 * its other fields freed while still reachable.
 */
PONY_API ATTRIBUTE_MALLOC void* pony_alloc_small_shared_start(pony_ctx_t* ctx,
  uint32_t sizeclass);

/// As pony_alloc_small_shared_start, when the struct is larger than HEAP_MAX.
PONY_API ATTRIBUTE_MALLOC void* pony_alloc_large_shared_start(pony_ctx_t* ctx,
  size_t size);

/** Reallocate memory on the current actor's heap.
 *
 * Take heap memory and expand it. This is a no-op if there's already enough
 * space, otherwise it allocates and copies. The old memory must have been
 * allocated via pony_alloc(), pony_alloc_small(), or pony_alloc_large().
 */
PONY_API ATTRIBUTE_MALLOC void* pony_realloc(pony_ctx_t* ctx, void* p, size_t size, size_t copy);

/** Allocate memory with a finaliser.
 *
 * Attach a finaliser that will be run on memory when it is collected. Such
 * memory cannot be safely realloc'd.
 */
PONY_API void* pony_alloc_final(pony_ctx_t* ctx, size_t size);

/// Allocate using a HEAP_INDEX instead of a size in bytes.
PONY_API void* pony_alloc_small_final(pony_ctx_t* ctx,
  uint32_t sizeclass);

/// Allocate when we know it's larger than HEAP_MAX.
PONY_API void* pony_alloc_large_final(pony_ctx_t* ctx, size_t size);

/// Request collection at the current actor's next eligible GC check.
PONY_API void pony_triggergc(pony_ctx_t* ctx);

/** Start gc tracing for sending.
 *
 * Call this before sending a message if it has anything in it that can be
 * GCed. Then trace all the GCable items, then call pony_send_done. `to` is the
 * message's destination actor: the send-trace uses it to recognise a self-send
 * (an object forwarded back to the sending actor) and pin such objects against
 * the local GC sweep while they round-trip through the actor's own queue, so
 * weighted reference counting amortises the owner acquire instead of
 * re-borrowing on every round-trip. Pass NULL if there is no meaningful
 * destination; the send is then never treated as a self-send.
 */
PONY_API void pony_gc_send(pony_ctx_t* ctx, pony_actor_t* to);

/** Start gc tracing for receiving.
 *
 * Call this when receiving a message if it has anything in it that can be
 * GCed. Then trace all the GCable items, then call pony_recv_done.
 */
PONY_API void pony_gc_recv(pony_ctx_t* ctx);

/** Finish gc tracing for sending.
 *
 * Call this after tracing the GCable contents.
 */
PONY_API void pony_send_done(pony_ctx_t* ctx);

/** Finish gc tracing for receiving.
 *
 * Call this after tracing the GCable contents.
 */
PONY_API void pony_recv_done(pony_ctx_t* ctx);

/** Continue gc tracing with another message.
 *
 * When sending multiple messages following each other, you can use this
 * function to trace the content of every message in one
 * pony_gc_send/pony_send_done round instead of doing one pair of calls for each
 * message. Call pony_send_next before tracing the content of a new message.
 * Using this function can reduce the amount of gc-specific messages
 * sent. `to` is the new message's destination actor (used for self-send
 * detection, the same as the pony_gc_send argument, and NULL likewise means
 * "no destination, never a self-send"); it takes effect only after the
 * previous message's trace has been finished.
 */
PONY_API void pony_send_next(pony_ctx_t* ctx, pony_actor_t* to);

/** Identifiers for reference capabilities when tracing.
 *
 * At runtime, we need to identify if the object is logically mutable,
 * immutable, or opaque.
 */
enum
{
  PONY_TRACE_MUTABLE = 0,
  PONY_TRACE_IMMUTABLE = 1,
  PONY_TRACE_OPAQUE = 2
};

/** Trace memory
 *
 * Call this on allocated blocks of memory that do not have object headers.
 * Call it also for a pointer that can point at an object of any type, such as
 * a Pony Pointer, which has no trace function of its own. The memory is traced
 * as opaque and with no type.
 *
 * This keeps an allocation in a Pony heap alive, but not what the allocation
 * references. It doesn't keep an actor alive when p points into the actor
 * itself, such as at one of its fields. Trace the actor for that.
 *
 * p must be NULL or point into live memory: an allocation in a Pony heap, an
 * actor, a constant, foreign memory or a stack frame. A pointer to the end of
 * an allocation points outside it. A pointer into another actor's heap must
 * come from a message to the current actor, or from an object that did, if the
 * trace of that object also keeps p's allocation alive. An opaque trace of the
 * object keeps only the object's own allocation alive. Otherwise, the memory
 * can be freed or belong to an unrelated allocation, and tracing it can corrupt
 * memory, even if nothing reads through p.
 */
PONY_API void pony_trace(pony_ctx_t* ctx, void* p);

/** Trace an object of a type that isn't routed.
 *
 * Trace a boxed tuple, such as a tuple held as an Any val, as opaque. An
 * opaque trace keeps the box alive but not the objects in it. C code has no
 * supported way to find those objects, so C code that holds them traces each
 * one itself. A mutable or immutable trace of a boxed tuple isn't guaranteed
 * to trace its elements, and a debug runtime can abort on such a trace when
 * the tuple holds objects. The same holds for pony_traceknown_routed,
 * pony_traceunknown and pony_traceunknown_routed.
 *
 * A routed type is one whose objects can share an address with an object of
 * another type: a type embedded at the start of a struct, a struct that starts
 * with an embedded field, a type with no size that is embedded somewhere, or a
 * type whose objects can start at the address of an embedded field with no
 * size. Such a field has its holder's address plus its offset, so it can share
 * its address with whatever starts at that offset. Whether a type is routed
 * depends on the whole program it is compiled into, so C code that traces a
 * Pony object should call pony_traceknown_routed, which takes any type. An
 * actor's type is never routed, so C code can trace an actor with this.
 * Called with a routed type, this can let the GC free a struct's fields while
 * they are still reachable.
 *
 * @param ctx The current context.
 * @param p The pointer being traced.
 * @param t The pony_type_t for the object pointed to.
 * @param m Logical mutability of the object pointed to.
 */
PONY_API void pony_traceknown(pony_ctx_t* ctx, void* p, pony_type_t* t, int m);

/** Trace an object of a routed type (see pony_traceknown).
 *
 * Use this in place of pony_traceknown when t is routed. It also takes any
 * other type, at the cost of reading t's embed_flags, so C code that can't know
 * whether t is routed calls this. An object of a routed type with no size can
 * share its address with whatever is at the same offset in the object that
 * holds it, so it is traced as opaque whatever m is.
 *
 * @param ctx The current context.
 * @param p The pointer being traced.
 * @param t The pony_type_t for the object pointed to.
 * @param m Logical mutability of the object pointed to.
 */
PONY_API void pony_traceknown_routed(pony_ctx_t* ctx, void* p,
  pony_type_t* t, int m);

/** Trace a field of unknown type that can't hold a routed type (see
 * pony_traceknown).
 *
 * Whether a type is routed depends on the whole program, so C code should call
 * pony_traceunknown_routed, which takes any type. An actor's type is never
 * routed, so C code can trace an actor with this. Called where a routed type
 * can be traced, this can let the GC free a struct's fields while they are
 * still reachable.
 *
 * @param ctx The current context.
 * @param p The pointer being traced.
 * @param m Logical mutability of the object pointed to.
 */
PONY_API void pony_traceunknown(pony_ctx_t* ctx, void* p, int m);

/** Trace a field of unknown type that can hold a routed type (see
 * pony_traceknown).
 *
 * Use this in place of pony_traceunknown when one of the types the field can
 * hold is routed. It also takes an object of any other type, so C code that
 * can't know whether a type is routed calls this.
 *
 * @param ctx The current context.
 * @param p The pointer being traced.
 * @param m Logical mutability of the object pointed to.
 */
PONY_API void pony_traceunknown_routed(pony_ctx_t* ctx, void* p, int m);

/** Initialize the runtime.
 *
 * Call this first. It will strip out command line arguments that you should
 * ignore and will return the remaining argc.
 *
 * Then call pony_start().
 *
 * The runtime can only be initialised and run once per process; it is not safe
 * to call this more than once.
 */
PONY_API int pony_init(int argc, char** argv);

/** Starts the pony runtime.
 *
 * Returns false if the runtime couldn't start, otherwise returns true with
 * the value pointed by exit_code set with pony_exitcode(), defaulting to 0.
 * exit_code can be NULL if you don't care about the exit code.
 *
 * This call will return when the pony program has terminated.
 *
 * language_features specifies which features of the runtime specific to the
 * Pony language, such as network, should be initialised.
 * If language_features is NULL, no feature will be initialised.
 *
 * The runtime can only be run once per process; it is not safe to call this
 * more than once.
 */
PONY_API bool pony_start(int* exit_code,
  const pony_language_features_init_t* language_features);

PONY_API int32_t pony_scheduler_index();

/** Set the exit code.
 *
 * The value returned by pony_start() will be 0 unless set to something else
 * with this call.
 */
PONY_API void pony_exitcode(int code);

/** Get the exit code.
 *
 * Get the value of the last pony_exitcode() call.
 */
PONY_API int pony_get_exitcode();

/** Result codes for the tracing category API.
 *
 * 0 = success, 1 = not available (not on a scheduler thread),
 * 2 = log file could not be opened.
 *
 * Keep in sync with _result() in packages/runtime_tracing/runtime_tracing.pony.
 */
#define PONY_TRACING_OK                0
#define PONY_TRACING_NOT_AVAILABLE     1
#define PONY_TRACING_LOG_FILE_ERROR    2

/** Enable additional tracing categories at runtime.
 *
 * Must be called from a scheduler thread (i.e. from within a running actor).
 * ORs the given category bitmask into the active set. Opens the trace output
 * file on the first call that enables any category.
 */
PONY_API int32_t pony_tracing_enable_categories(uint64_t categories);

/** Disable tracing categories at runtime.
 *
 * Must be called from a scheduler thread (i.e. from within a running actor).
 * Clears the given category bits from the active set.
 */
PONY_API int32_t pony_tracing_disable_categories(uint64_t categories);

/** Replace the active tracing categories at runtime.
 *
 * Must be called from a scheduler thread (i.e. from within a running actor).
 * Sets the active category set to exactly the given bitmask. Pass 0 to
 * disable all categories. Opens the trace output file on the first call that
 * enables any category.
 */
PONY_API int32_t pony_tracing_set_categories(uint64_t categories);

#if defined(__cplusplus)
}
#endif

#endif
