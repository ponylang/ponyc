trait ref AsioBackend
  """
  The ASIO event operations a connection or listener needs from the
  runtime. `RuntimeAsio` is the production implementation; test code
  can substitute a fake to intercept event subscriptions, timers, and
  readiness state without real ASIO events.

  A `TCPListener` or `TCPConnection` makes its own backend: an instance of
  its `Asio` type argument. Each actor that checks the connections of a listener
  with a `limit` makes one too, for its timer. A listener can create several of
  those actors, one after the other. After the listener has closed, a program
  can keep running until that timer fires.
  """
  new create(auth: AsioBackendAuth)
    """
    Make a backend. A `TCPListener` or `TCPConnection` passes an
    `AsioBackendAuth` that it makes from the authority it was given. An
    implementation that does not use the runtime's ASIO events can ignore
    `auth`.
    """

  fun ref create_event(fd: U32): AsioEventID
    """
    Create a one-shot read/write ASIO event for `fd`. The actor that makes
    the call owns the event.
    """

  fun ref destroy(event: AsioEventID)
    """
    Destroy an ASIO event. Call it only when the actor's `_event_notify` gets
    the event's last notification, the one for which
    `AsioEvent.disposable(flags)` is true. Before that, a release runtime does
    nothing and a debug runtime stops on an assertion.
    """

  fun ref unsubscribe(event: AsioEventID)
    """
    Unsubscribe an ASIO event. A notification that is already on its way can
    still arrive. The last one for the event is the notification for which
    `AsioEvent.disposable(flags)` is true.
    """

  fun ref resubscribe_read(event: AsioEventID)
    """
    Re-arm the read side of a one-shot event.
    """

  fun ref resubscribe_write(event: AsioEventID)
    """
    Re-arm the write side of a one-shot event.
    """

  fun ref create_timer_event(nsec: U64): AsioEventID
    """
    Create a timer ASIO event that fires after `nsec` nanoseconds. The
    actor that makes the call owns the event.
    """

  fun ref set_timer(event: AsioEventID, nsec: U64)
    """
    Reset a timer event to fire after `nsec` nanoseconds.
    """

  fun ref set_readable(event: AsioEventID)
    """
    Mark the event as readable.
    """

  fun ref set_unreadable(event: AsioEventID)
    """
    Mark the event as not readable.
    """

  fun ref set_writeable(event: AsioEventID)
    """
    Mark the event as writeable.
    """

  fun ref set_unwriteable(event: AsioEventID)
    """
    Mark the event as not writeable.
    """

  fun ref event_fd(event: AsioEventID): U32
    """
    Return the file descriptor stored in an ASIO event. For an event the
    calling actor does not own, the runtime's result is `U32.max_value()`.
    """

  fun ref get_disposable(event: AsioEventID): Bool
    """
    True when the runtime has marked the event disposable. That happens when
    the event is unsubscribed: at once for some events, and for others when
    the runtime has handled the request. A true result does not mean that
    `destroy` can be called; see `destroy`.
    """
