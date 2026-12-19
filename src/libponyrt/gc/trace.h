#ifndef gc_trace_h
#define gc_trace_h

#include "../pony.h"
#include <platform.h>

PONY_EXTERN_C_BEGIN

void ponyint_gc_mark(pony_ctx_t* ctx);

void ponyint_mark_done(pony_ctx_t* ctx);

/** Traces a boxed tuple: visits the box with mode m and runs walk on it once
 * per trace for each (box, walk) pair. The walk traces the box's elements.
 * box must be a boxed tuple or a tagged pointer, never NULL, and m must be
 * PONY_TRACE_OPAQUE.
 */
PONY_API void ponyint_trace_tuple(pony_ctx_t* ctx, void* box,
  pony_trace_fn walk, int m);

PONY_EXTERN_C_END

#endif
