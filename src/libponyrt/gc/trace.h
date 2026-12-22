#ifndef gc_trace_h
#define gc_trace_h

#include "../pony.h"
#include <platform.h>

PONY_EXTERN_C_BEGIN

void ponyint_gc_mark(pony_ctx_t* ctx);

void ponyint_mark_done(pony_ctx_t* ctx);

/** Traces a boxed tuple: visits the box opaquely and runs walk on it. For each
 * (box, walk) pair, the walk runs once per trace, or at most twice in a
 * collection. The walk traces the box's elements with the walk's mode. box must
 * be a boxed tuple or a tagged pointer, never NULL.
 */
PONY_API void ponyint_trace_tuple(pony_ctx_t* ctx, void* box,
  pony_trace_fn walk);

/** Visits box as opaque and returns true when the pair (box, key) isn't in the
 * trace's cache; the caller must then walk box's elements. Returns false
 * without a visit for a tagged pointer and for a pair in the cache. The cache
 * is small: a later pair can take an earlier pair's slot, and then the earlier
 * pair returns true again. key identifies the caller's walk: callers that walk
 * a box differently must pass different keys. box must be a tagged pointer or
 * a boxed tuple whose descriptor has PONY_TUPLE_HAS_TRACED_ELEMENT.
 */
PONY_API bool ponyint_trace_box(pony_ctx_t* ctx, void* box, void* key);

/** Empties the pairs ponyint_trace_box holds. Call it at the end of a send,
 * receive or mark trace, after the trace stack is drained: a function run from
 * the stack can add a pair, and a pair left in the cache would make
 * ponyint_trace_box skip a box in the next trace. A local mark gets a new,
 * empty context instead.
 */
void ponyint_trace_box_cache_clear(pony_ctx_t* ctx);

PONY_EXTERN_C_END

#endif
