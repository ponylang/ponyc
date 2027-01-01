#ifndef PONY_COMMON_RUNTIME_NAMES_H
#define PONY_COMMON_RUNTIME_NAMES_H

// The names of runtime functions that codegen and libponylto's passes match
// by name. Each name is a string literal.

// The runtime functions that allocate a new object in the running actor's
// heap. The heap records every chunk it creates in the page map, so
// ponyint_pagemap_get_chunk finds a chunk for each address inside the returned
// object. pony_alloc and pony_alloc_final return NULL for a size of 0.
//
// pony_realloc also returns new heap memory. It is not in the list because it
// moves an existing object: it copies the old contents to the new memory.
// pony_alloc_msg and pony_create return pool memory, so they are not in the
// list.
#define PONY_HEAP_ALLOC_NAMES \
  "pony_alloc", \
  "pony_alloc_small", \
  "pony_alloc_large", \
  "pony_alloc_small_shared_start", \
  "pony_alloc_large_shared_start", \
  "pony_alloc_final", \
  "pony_alloc_small_final", \
  "pony_alloc_large_final"

// The check before a store into a struct field or through a Pointer
// (ponyint_gc_native_store in src/libponyrt/sched/scheduler.c).
#define PONY_GC_NATIVE_STORE_NAME "ponyint_gc_native_store"

// Loads the current actor from a scheduler context for mid-behavior GC polls
// (ponyint_gc_actor in src/libponyrt/gc/marklocal.c).
#define PONY_GC_ACTOR_NAME "ponyint_gc_actor"

// Returns whether a recursive call can still collect
// (ponyint_gc_has_stack in src/libponyrt/gc/marklocal.c).
#define PONY_GC_HAS_STACK_NAME "ponyint_gc_has_stack"

// Switches ctx->current to another actor (ponyint_become in
// src/libponyrt/actor/actor.c).
#define PONY_BECOME_NAME "ponyint_become"

#endif
