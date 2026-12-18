class RuntimeAsio is AsioBackend
  """
  Delegates every ASIO operation to the runtime's `pony_asio_event_*`
  functions. Production connections use this via the default type
  parameter on `TCPConnection`.

  `create_event` subscribes the calling actor to any descriptor number. It
  does not check that the caller opened it.
  """
  new create(auth: AsioBackendAuth) =>
    """
    Make a backend for the runtime's ASIO events.
    """
    None

  fun create_event(fd: U32): AsioEventID =>
    _PonyAsio.create_event(fd)

  fun destroy(event: AsioEventID) =>
    _PonyAsio.destroy(event)

  fun unsubscribe(event: AsioEventID) =>
    _PonyAsio.unsubscribe(event)

  fun resubscribe_read(event: AsioEventID) =>
    _PonyAsio.resubscribe_read(event)

  fun resubscribe_write(event: AsioEventID) =>
    _PonyAsio.resubscribe_write(event)

  fun create_timer_event(nsec: U64): AsioEventID =>
    _PonyAsio.create_timer_event(nsec)

  fun set_timer(event: AsioEventID, nsec: U64) =>
    _PonyAsio.set_timer(event, nsec)

  fun set_readable(event: AsioEventID) =>
    _PonyAsio.set_readable(event)

  fun set_unreadable(event: AsioEventID) =>
    _PonyAsio.set_unreadable(event)

  fun set_writeable(event: AsioEventID) =>
    _PonyAsio.set_writeable(event)

  fun set_unwriteable(event: AsioEventID) =>
    _PonyAsio.set_unwriteable(event)

  fun event_fd(event: AsioEventID): U32 =>
    _PonyAsio.event_fd(event)

  fun get_disposable(event: AsioEventID): Bool =>
    _PonyAsio.get_disposable(event)
