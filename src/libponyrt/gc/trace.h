#ifndef gc_trace_h
#define gc_trace_h

#include "../pony.h"
#include <platform.h>

PONY_EXTERN_C_BEGIN

void ponyint_gc_mark(pony_ctx_t* ctx);

void ponyint_mark_done(pony_ctx_t* ctx);

/** Traces a boxed tuple: visits the box opaquely and runs walk on it once per
 * trace for each (box, walk) pair. The walk traces the box's elements with
 * the walk's mode. box must be a boxed tuple or a tagged pointer, never NULL.
 */
PONY_API void ponyint_trace_tuple(pony_ctx_t* ctx, void* box,
  pony_trace_fn walk);

PONY_EXTERN_C_END

#endif
