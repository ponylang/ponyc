#ifndef asio_eventset_h
#define asio_eventset_h

#include "../ds/hash.h"
#include <platform.h>

PONY_EXTERN_C_BEGIN

struct asio_event_t;

DECLARE_HASHMAP(ponyint_asio_eventmap, asio_eventmap_t, struct asio_event_t);

#define ASIO_EVENTSET_INLINE 3

/* The asio events an actor has created and not yet destroyed. An actor gets
 * its set when it creates its first event. Only the thread that is running
 * the actor, or the thread that destroys it, touches the set. A zero-filled
 * set is a valid empty set.
 *
 * The set keeps the first few events in place and finds them by a scan,
 * which is all an actor with one socket and a timer needs. It keeps any
 * others in a hash map, so an actor with many events still finds each one in
 * constant time. An empty slot is NULL, and more is NULL when there is no
 * map. */
typedef struct asio_eventset_t
{
  struct asio_event_t* few[ASIO_EVENTSET_INLINE];
  asio_eventmap_t* more;
} asio_eventset_t;

/// Whether ev is in the set. Compares the pointer and does not read the
/// event. NULL is in no set.
bool ponyint_asio_eventset_contains(asio_eventset_t* set,
  struct asio_event_t* ev);

/// Adds an event that is not NULL and not in the set.
void ponyint_asio_eventset_add(asio_eventset_t* set, struct asio_event_t* ev);

/// Removes an event. Does nothing when the event is not in the set.
void ponyint_asio_eventset_remove(asio_eventset_t* set,
  struct asio_event_t* ev);

size_t ponyint_asio_eventset_size(asio_eventset_t* set);

/// Frees what the set allocated, and leaves it empty. Does not free the set.
void ponyint_asio_eventset_destroy(asio_eventset_t* set);

PONY_EXTERN_C_END

#endif
