use @pony_asio_event_create[AsioEventID](
  fd: U32,
  flags: U32,
  nsec: U64,
  noisy: Bool)
use @pony_asio_event_destroy[None](event: AsioEventID)
use @pony_asio_event_fd[U32](event: AsioEventID)
use @pony_asio_event_get_disposable[Bool](event: AsioEventID)
use @pony_asio_event_resubscribe_read[None](event: AsioEventID)
use @pony_asio_event_resubscribe_write[None](event: AsioEventID)
use @pony_asio_event_set_readable[None](event: AsioEventID, readable: Bool)
use @pony_asio_event_set_writeable[None](event: AsioEventID, writeable: Bool)
use @pony_asio_event_setnsec[None](event: AsioEventID, nsec: U64)
use @pony_asio_event_unsubscribe[None](event: AsioEventID)

primitive _PonyAsio
  """
  Wrappers for the runtime's `pony_asio_event_*` functions. Used internally to
  subscribe socket and timer events with the ASIO backend.

  An actor can use only the events it created and has not destroyed. With any
  other ID, `AsioEvent.none()` included, every function here does nothing.
  `get_disposable` then returns `false` and `event_fd` returns
  `U32.max_value()`.

  After `unsubscribe`, a notification that is already on its way can still
  arrive. The last one for the event is the notification for which
  `AsioEvent.disposable(flags)` is true. Call `destroy` when the actor's
  `_event_notify` gets that one, and not before. Before that, a release
  runtime does nothing and a debug runtime stops on an assertion.
  `get_disposable` can be true earlier, so it does not show that `destroy` can
  be called.

  Once an actor has called `unsubscribe` for an event, `set_timer`, the two
  `resubscribe` functions and a second `unsubscribe` do nothing for it.
  """
  fun create_event(fd: U32): AsioEventID =>
    """
    Create a one-shot read/write ASIO event for `fd`. The actor that makes the
    call owns the event and receives its notifications.

    Returns `AsioEvent.none()` when the calling actor has no `_event_notify`
    behaviour, when the actor is being destroyed, or when the asio system has
    stopped.
    """
    @pony_asio_event_create(fd, AsioEvent.read_write_oneshot(), 0, true)

  fun destroy(event: AsioEventID) =>
    @pony_asio_event_destroy(event)

  fun event_fd(event: AsioEventID): U32 =>
    @pony_asio_event_fd(event)

  fun get_disposable(event: AsioEventID): Bool =>
    @pony_asio_event_get_disposable(event)

  fun resubscribe_read(event: AsioEventID) =>
    @pony_asio_event_resubscribe_read(event)

  fun resubscribe_write(event: AsioEventID) =>
    @pony_asio_event_resubscribe_write(event)

  fun set_readable(event: AsioEventID) =>
    @pony_asio_event_set_readable(event, true)

  fun set_unreadable(event: AsioEventID) =>
    @pony_asio_event_set_readable(event, false)

  fun set_writeable(event: AsioEventID) =>
    @pony_asio_event_set_writeable(event, true)

  fun set_unwriteable(event: AsioEventID) =>
    @pony_asio_event_set_writeable(event, false)

  fun create_timer_event(nsec: U64, noisy: Bool = true): AsioEventID =>
    """
    Create a timer ASIO event that fires after `nsec` nanoseconds. The actor
    that makes the call owns the event and receives its notifications. The
    program keeps running while it has a noisy event.

    Returns `AsioEvent.none()` when the calling actor has no `_event_notify`
    behaviour, when the actor is being destroyed, or when the asio system has
    stopped.
    """
    @pony_asio_event_create(0, AsioEvent.timer(), nsec, noisy)

  fun set_timer(event: AsioEventID, nsec: U64) =>
    @pony_asio_event_setnsec(event, nsec)

  fun unsubscribe(event: AsioEventID) =>
    @pony_asio_event_unsubscribe(event)
