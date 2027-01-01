#ifndef gc_embedflags_h
#define gc_embedflags_h

/* The flags the compiler records in pony_type_t's embed_flags.
 *
 * PONY_EMBED_ROUTED: the type is routed (pony.h, at pony_traceknown): an object
 * of the type can share its address with an object of another type. Traces of
 * it go through pony_traceknown_routed or pony_traceunknown_routed.
 * PONY_EMBED_IN_ACTOR: an object of the type can be inside an actor.
 * PONY_EMBED_ACTOR_LOOKUP: the type is an actor with an embedded field, so the
 * runtime must be able to find the actor from the address of that field.
 * PONY_EMBED_AT_START: the type is embedded as the first field with a non-zero
 * size of some struct, so it can share the start of an allocation of another
 * type.
 * PONY_TUPLE_HAS_TRACED_ELEMENT: the type is a tuple with an element the GC
 * traces. A boxed tuple's descriptor has no trace function, except in
 * programs that take the fallback (gentrace.c, at takes_fallback), so
 * only a walk over its fields traces those elements.
 * PONY_FINAL_NEEDS_NO_REFS: the type is a class with a finaliser, and that
 * finaliser and those of its embedded fields use the object only to read
 * primitive fields, its own or those of an object embedded in it. So the
 * objects that it refers to can be freed before those finalisers run. If the
 * flag isn't set on a type with a finaliser, the finaliser may use what the
 * object refers to. A type that the compiler didn't make doesn't have the flag.
 */
#define PONY_EMBED_ROUTED 0x01
#define PONY_EMBED_IN_ACTOR 0x02
#define PONY_EMBED_ACTOR_LOOKUP 0x04
#define PONY_EMBED_AT_START 0x08
#define PONY_TUPLE_HAS_TRACED_ELEMENT 0x10
#define PONY_FINAL_NEEDS_NO_REFS 0x20

#endif
