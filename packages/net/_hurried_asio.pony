class \nodoc\ _HurriedAsio is AsioBackend
  """
  An AsioBackend that delegates to RuntimeAsio, with a timer that fires after a
  thousandth of the time. A timer that another backend made keeps its time.
  """
  let _inner: RuntimeAsio
  var _timer: AsioEventID = AsioEvent.none()

  new create(auth: AsioBackendAuth) => _inner = RuntimeAsio(auth)

  fun ref create_event(fd: U32): AsioEventID => _inner.create_event(fd)

  fun ref destroy(event: AsioEventID) => _inner.destroy(event)

  fun ref unsubscribe(event: AsioEventID) => _inner.unsubscribe(event)

  fun ref resubscribe_read(event: AsioEventID) => _inner.resubscribe_read(event)

  fun ref resubscribe_write(event: AsioEventID) =>
    _inner.resubscribe_write(event)

  fun ref create_timer_event(nsec: U64): AsioEventID =>
    _timer = _inner.create_timer_event(_hurried(nsec))
    _timer

  fun ref set_timer(event: AsioEventID, nsec: U64) =>
    let nsec' = if event is _timer then _hurried(nsec) else nsec end
    _inner.set_timer(event, nsec')

  fun _hurried(nsec: U64): U64 =>
    // A time of 0 would switch the timer off.
    (nsec / 1_000).max(1)

  fun ref set_readable(event: AsioEventID) =>
    _inner.set_readable(event)

  fun ref set_unreadable(event: AsioEventID) =>
    _inner.set_unreadable(event)

  fun ref set_writeable(event: AsioEventID) =>
    _inner.set_writeable(event)

  fun ref set_unwriteable(event: AsioEventID) =>
    _inner.set_unwriteable(event)

  fun ref event_fd(event: AsioEventID): U32 =>
    _inner.event_fd(event)

  fun ref get_disposable(event: AsioEventID): Bool =>
    _inner.get_disposable(event)
