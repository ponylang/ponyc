# How asio events behave in the runtime

An asio event connects an actor to something the operating system reports: a socket that became readable, a timer that expired, a signal, a child process that exited. The runtime's asio thread waits for those reports and sends each one to the actor as a message to its `_event_notify` behaviour. Pony code refers to an event by its `AsioEventID`.

Use these rules when you change the asio code in `src/libponyrt/asio`, the socket functions in `src/libponyrt/lang/socket.c`, or standard library code that owns events.

## An actor gets notifications for events it no longer uses

This follows from how epoll, kqueue and the Windows backend work, and the runtime cannot remove it. The asio thread and the owning actor run at the same time. When the actor unsubscribes an event, a notification for that event can already be on its way:

- A notification can already be in the actor's mailbox.
- On epoll and kqueue, the asio thread can be handling a batch of reports that the kernel returned before the unsubscribe.
- A signal that arrives after the actor unsubscribes, and before the asio thread handles the unsubscribe, still notifies the actor.
- On Windows, a timer's callback can run before the asio thread handles the cancel, and a pipe or standard input event can report once more before the asio thread handles the unsubscribe.

So an actor's `_event_notify` must expect notifications for IDs it does not currently hold (for example, a retired event or a losing Happy Eyeballs connect attempt). An actor that can let go of an ID before its last notification must still destroy the event when `ASIO_DISPOSABLE` arrives. If the event is already unsubscribed, the actor must drop stale notifications rather than cleaning up or closing a descriptor twice, because the operating system can already have reassigned that descriptor number. If an actor can leave an unheld event still subscribed, `_event_notify` must unsubscribe it so it does not keep the actor and program alive; the actor may close the event's descriptor only when the backend leaves socket closing to the caller (epoll and kqueue, not Windows) and the notification proves the event is a socket. An error notification alone does not distinguish a socket from a timer, so an actor must not close a descriptor on an error notification for an unheld ID.

The last notification the runtime sends for an event has the flags `ASIO_DISPOSABLE` (`AsioEvent.disposable(flags)` is true). After it, the runtime sends nothing more for that event. The owner destroys the event when it gets that notification, and not before.

## IDs and file descriptors are reused

An `AsioEventID` is the address of the event. After an actor destroys an event, the allocator can give the same address to the next event that actor creates. The operating system reuses file descriptor numbers in the same way.

An ID an actor kept from an old event can therefore come to refer to a different, live event of the same actor. A call with that ID then acts on the new event. The runtime does not prevent this. It comes with building on epoll, kqueue, the Windows APIs and POSIX file descriptors.

The garbage collector traces any `AsioEventID` that stays reachable from an actor (in a field, reachable object, or message), because `AsioEventID` is a `Pointer` (see [`Pointer[A]` tracing in Capabilities and Garbage Collection](language/capabilities-and-gc.md#tag-references-are-opaque-and-garbage-collection-tracing-follows-the-capabilities-reachable-for-each-runtime-value)). After `pony_asio_event_destroy` frees an event, its pool memory can become part of an actor's heap. A trace of the old ID can then violate memory safety, even if the actor never passes the ID to another asio function. So an actor must not keep the ID of a destroyed event: it clears the stored ID (for example, to `AsioEvent.none()`) before or when it destroys the event.

## An event belongs to the actor that creates it

`pony_asio_event_create` takes no owner. The owner is the actor that makes the call, and only that actor can use the event. Each actor keeps the set of events it has created and not yet destroyed. The actor holds a pointer to the set, and the set is allocated when the actor creates its first event, so an actor that never creates an event allocates no set. Only the thread that is running the actor, or the thread that destroys it, reads or writes the set, so it needs no synchronisation.

Creation gives no event (`AsioEvent.none()`) when:

- the requested flags are the ones for a disposed or destroyed event;
- no actor is running on the calling thread;
- the calling actor has no `_event_notify` behaviour;
- the calling actor is being destroyed, because it would be freed before a notification could reach it;
- the asio system has stopped, because nothing would ever send the `ASIO_DISPOSABLE` notification that lets the owner destroy the event.

A runtime built for systematic testing has no asio thread. It stops the program on any attempt to create an event with valid flags.

A primitive's `_init` runs with the `Main` actor as the running actor, so an event created there belongs to `Main`. A primitive's `_final` runs after the asio system has stopped, so it gets no event.

A class's `_final` can run while its actor is live, when the actor collects garbage. An event created there belongs to that actor. Nothing holds its ID afterwards except the notifications the actor gets, so the actor can unsubscribe it only from `_event_notify`.

A finaliser runs as the actor that allocated the object, which need not be the actor that last used it. If the object holds an event of another actor, the finaliser's calls on that event do nothing, like any other call from an actor that does not own the event.

The functions that open a socket and create its event in one call (`pony_os_listen_*`, `pony_os_connect_*`) follow the same rule. When they can't create the event, they close the socket.

## The runtime checks an ID before it reads the event

Every runtime function that Pony code can call with an event first looks the pointer up in the calling actor's set (`ponyint_asio_event_owned`). The lookup compares the pointer and does not read the event. If the pointer is not in the set, the function gives the result it gives for `AsioEvent.none()`. It reads and writes nothing through the pointer, and it does not assert.

That one check covers a pointer that was never an event, an event that belongs to another actor, and an event the actor has already destroyed. A test fake can also give an actor an ID that the runtime never made, and calls with it get the same result. A fake ID must be null (`AsioEvent.none()`), or point to constant memory or live foreign memory (such as memory from `malloc`) that stays live for as long as any actor can keep or trace it. The garbage collector traces a fake ID too, so an arbitrary, freed, or expired stack address can violate memory safety.

A new `PONY_API` function that takes an `asio_event_t*` must make this check before it uses the event. `ponyint_asio_event_send`, which delivers a notification, does not make it and is not exported: the asio thread calls it, and so do the backends on the owner's thread after they have made the check.

Every call on an event must come from the actor that owns it, not only its creation. A call from another actor does nothing, so that actor can't unsubscribe or destroy the event for its owner.

## After an actor unsubscribes, its requests for that event do nothing

An event records that its owner has called unsubscribe for it. From then on, a second unsubscribe, a change to a timer, and a request to rearm the event all return without doing anything.

`pony_os_accept` returns `-1` for an unsubscribed event and does not use its descriptor. The owner can have closed the socket, and the operating system can have given the descriptor to another socket.

The asio thread must not get a request for an event after the request that ends with `ASIO_DISPOSABLE`. The owner frees the event when it gets that notification, and the asio thread could handle the later request after the event is freed.

## An event can be destroyed only after its owner receives its last notification

When an actor unsubscribes an event, its request waits in a queue for the asio thread, and the event must outlive that request. The thread that sends the `ASIO_DISPOSABLE` notification stores, on the event, which message carries it. That store is the thread's last use of the event. When the actor's thread takes a message for `_event_notify` off the actor's queue, it compares the message with the stored one, and on a match records that the event is disposed. `pony_asio_event_destroy` frees the event only when that is recorded.

The event's flags can't serve for this: on epoll and kqueue, the owner's own unsubscribe of an fd or timer event sets them to `ASIO_DISPOSABLE` at once, and standard library code reads them to test whether it has already unsubscribed. A mark that the sending thread sets when it sends the notification can't either: the event also keeps its owner alive, so an actor that destroyed the event between the send and the arrival could be collected before the notification reached its queue.

The comparison is with the message, not with its contents, because an actor can send itself a message with the same contents.

Destroying an event that the actor owns, before the actor has received that notification, is an error in the caller. A debug runtime asserts. A release runtime leaves the event alone, and the notification still arrives. The event then stays alive until the actor destroys it on that notification: until then the actor is not collected, and an event that keeps the program running still does.

## An actor's `_event_notify` has one signature

The runtime builds the notification message itself: an `AsioEventID` and two `U32` values. It does not go through the code the compiler generates for a call to a trait method. So on an actor, `_event_notify` must be exactly:

```pony
be _event_notify(event: AsioEventID, flags: U32, arg: U32)
```

The compiler rejects any other signature for an actor's `_event_notify`, including one the actor inherits. This is an exception to the rules that let an override accept wider parameter types, add parameters with defaults, or implement a behaviour with a function. A class can declare a method named `_event_notify` with any signature, because the runtime never sends to a class.
