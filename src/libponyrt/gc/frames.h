#ifndef GC_FRAMES_H
#define GC_FRAMES_H

#include "marklocal.h"

PONY_EXTERN_C_BEGIN

void ponyint_gc_maps_init(void);
void ponyint_gc_maps_destroy(void);
// Traces the roots of frame and of its parents. Returns false if it can't trace
// all of them. Sets *cost to how much the actor can allocate in about the time
// that this took, in bytes.
bool ponyint_gc_trace_frames(pony_ctx_t* ctx, gc_frame_t* frame, size_t* cost);

PONY_EXTERN_C_END

#endif
