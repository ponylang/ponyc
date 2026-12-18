use "pony_test"

class \nodoc\ iso _TestPlaceholderDestroysStaleEvent is UnitTest
  """
  An actor can assign `TCPConnection.none()` over a closed connection before
  that connection's last notifications arrive. The placeholder then gets
  them. It drops a readiness message for the unsubscribed event and destroys
  the event on its last notification.
  """
  fun name(): String => "net/PlaceholderDestroysStaleEvent"

  fun apply(h: TestHelper) =>
    h.dispose_when_done(_TestPlaceholderStaleEventActor(h))
    h.long_test(5_000_000_000)

actor \nodoc\ _TestPlaceholderStaleEventActor
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  var _fd: U32 = -1
  var _stale: AsioEventID = AsioEvent.none()

  new create(h: TestHelper) =>
    _h = h
    // The event stands in for the one a closed connection left behind. The
    // socket is one this test owns.
    let fd = @socket(_AF.inet(), _SOCK.stream(), _SO.none())
    if fd < 0 then
      _h.fail("could not open a socket")
      _h.complete(false)
      return
    end
    _fd = fd.u32()
    _stale = _PonyAsio.create_event(_fd)
    if _stale.is_null() then
      _h.fail("could not create an event")
      _h.complete(false)
      return
    end
    _PonyAsio.unsubscribe(_stale)
    ifdef not windows then
      RuntimeBackend(TCPBackendAuth(_h.env.root)).close(_fd)
    end
    _tcp_connection._event_notify(_stale, AsioEvent.read_write())

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    None

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if (event isnt _stale) or (not AsioEvent.disposable(flags)) then
      _tcp_connection._event_notify(event, flags)
      return
    end

    _h.assert_eq[U32](_fd, _PonyAsio.event_fd(event), "before destroy")
    _tcp_connection._event_notify(event, flags)
    // The runtime reports this value for an event the actor does not own,
    // which is the case once the event is destroyed.
    _h.assert_eq[U32](
      U32.max_value(),
      _PonyAsio.event_fd(event),
      "after destroy")
    _h.complete(true)

class \nodoc\ iso _TestPlaceholderClosesLiveForeignEvent is UnitTest
  """
  An actor can assign `TCPConnection.none()` over a connection that is still
  open. The placeholder then gets a readiness notification for the
  connection's event, which is still subscribed. It unsubscribes the event,
  closes the socket, and destroys the event on its last notification.

  The actors here use a new placeholder and a placeholder that was hard
  closed, and notifications that are readable and writeable, readable only,
  and writeable only.
  """
  fun name(): String => "net/PlaceholderClosesLiveForeignEvent"

  fun apply(h: TestHelper) =>
    let cases: Array[(String, Bool, U32)] val =
      [
        ("new placeholder", false, AsioEvent.read_write())
        ("hard-closed placeholder", true, AsioEvent.read_write())
        ("readable only", false, AsioEvent.read())
        ("writeable only", false, AsioEvent.write())
      ]
    for (action, hard_closed, flags) in cases.values() do
      h.expect_action(action)
      h.dispose_when_done(
        _TestPlaceholderLiveEventActor(h, action, hard_closed, flags, true))
    end
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestPlaceholderKeepsDescriptorOnErroredEvent is UnitTest
  """
  A `TCPConnection.none()` placeholder that gets an error notification for a
  subscribed event unsubscribes the event and destroys it on its last
  notification. It does not close the event's descriptor, because the event
  can be a timer's. A readiness notification that arrives after the
  unsubscribe does not close the descriptor either.
  """
  fun name(): String => "net/PlaceholderKeepsDescriptorOnErroredEvent"

  fun apply(h: TestHelper) =>
    h.expect_action("errored")
    h.dispose_when_done(
      _TestPlaceholderLiveEventActor(
        h, "errored", false, _AsioErrorFlag(), false))
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestPlaceholderKeepsDescriptorOnTimerEvent is UnitTest
  """
  A `TCPConnection.none()` placeholder that gets a timer notification
  unsubscribes the event and destroys it on its last notification. It does
  not close the event's descriptor. One actor here delivers timer flags for a
  socket's event and checks the socket. The other makes a timer and lets the
  timer's own notification reach the placeholder.
  """
  fun name(): String => "net/PlaceholderKeepsDescriptorOnTimerEvent"

  fun apply(h: TestHelper) =>
    h.expect_action("timer flags")
    h.expect_action("timer")
    h.dispose_when_done(
      _TestPlaceholderLiveEventActor(
        h, "timer flags", false, AsioEvent.timer(), false))
    h.dispose_when_done(_TestPlaceholderTimerActor(h, "timer"))
    h.long_test(5_000_000_000)

actor \nodoc\ _TestPlaceholderLiveEventActor
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  """
  Holds a placeholder and the subscribed event of a bound UDP socket that the
  test owns. Delivers one notification with `flags` for the event to the
  placeholder, then checks the socket and waits for the event's last
  notification. `expect_closed` says whether the placeholder must close the
  socket.

  `_socket_open` compares the port the descriptor number is bound to with
  this socket's port. An open descriptor number is not enough: another thread
  can open a descriptor with the same number as soon as this one is closed.

  `dispose` unsubscribes the event if the placeholder did not, so a test that
  fails does not keep the test program alive. It closes the socket only when
  the test still owns it.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _action: String
  let _flags: U32
  let _expect_closed: Bool
  let _udp: UDPRuntimeBackend
  var _fd: U32 = -1
  var _port: U16 = 0
  // True from the bind until the placeholder gets a notification that must
  // make it close the socket.
  var _owns_socket: Bool = false
  var _live: AsioEventID = AsioEvent.none()

  new create(h: TestHelper,
    action: String,
    hard_closed: Bool,
    flags: U32,
    expect_closed: Bool)
  =>
    _h = h
    _action = action
    _flags = flags
    _expect_closed = expect_closed
    _udp = UDPRuntimeBackend(UDPBackendAuth(_h.env.root))
    if hard_closed then
      _tcp_connection.hard_close()
    end
    let host = ifdef linux then "127.0.0.2" else "127.0.0.1" end
    _live = _udp.bind(host, "0", IP4)
    if _live.is_null() then
      _h.fail(_action + ": bind failed")
      _h.complete(false)
      return
    end
    _fd = _PonyAsio.event_fd(_live)
    _owns_socket = true
    let addr: NetAddress ref = NetAddress
    if (not _udp.sockname(_fd, addr)) or (addr.port() == 0) then
      _h.fail(_action + ": sockname failed")
      _h.complete(false)
      return
    end
    _port = addr.port()

    if _expect_closed then
      _owns_socket = false
    end
    _tcp_connection._event_notify(_live, _flags)

    // On Windows the runtime closes the socket when it handles the
    // unsubscribe, so there is nothing to check here.
    ifdef not windows then
      if _expect_closed then
        _h.assert_false(_socket_open(), _action + ": socket still open")
      else
        _h.assert_true(_socket_open(), _action + ": socket closed")
        // The event is unsubscribed now, so the placeholder must leave the
        // socket alone.
        _tcp_connection._event_notify(_live, AsioEvent.read_write())
        _h.assert_true(
          _socket_open(),
          _action + ": socket closed by a notification after the unsubscribe")
      end
    end

  fun ref _socket_open(): Bool =>
    """
    True when the descriptor number is still the socket this actor bound.
    """
    let addr: NetAddress ref = NetAddress
    _udp.sockname(_fd, addr) and (addr.port() == _port)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    None

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if (event isnt _live) or (not AsioEvent.disposable(flags)) then
      _tcp_connection._event_notify(event, flags)
      return
    end

    // This notification arrives only if the event was unsubscribed.
    _h.assert_eq[U32](
      _fd,
      _PonyAsio.event_fd(event),
      _action + ": before destroy")
    _tcp_connection._event_notify(event, flags)
    // The runtime reports this value for an event the actor does not own,
    // which is the case once the event is destroyed.
    _h.assert_eq[U32](
      U32.max_value(),
      _PonyAsio.event_fd(event),
      _action + ": after destroy")
    _live = AsioEvent.none()
    ifdef not windows then
      if not _expect_closed then
        _h.assert_true(
          _socket_open(),
          _action + ": socket closed after the last notification")
      end
    end
    _h.complete_action(_action)

  be dispose() =>
    if not _live.is_null() then
      _PonyAsio.unsubscribe(_live)
    end
    ifdef not windows then
      if _owns_socket and _socket_open() then
        _owns_socket = false
        _udp.close(_fd)
      end
    end

actor \nodoc\ _TestPlaceholderTimerActor
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  """
  Holds a placeholder and a timer the test makes. The timer's notification
  goes to the placeholder, which must unsubscribe the timer. The test
  completes when the timer's last notification has been destroyed through the
  placeholder.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _action: String
  var _timer: AsioEventID = AsioEvent.none()
  var _fired: Bool = false

  new create(h: TestHelper, action: String) =>
    _h = h
    _action = action
    _timer = _PonyAsio.create_timer_event(1_000_000)
    if _timer.is_null() then
      _h.fail(_action + ": could not create a timer")
      _h.complete(false)
    end

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    None

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if event isnt _timer then
      _tcp_connection._event_notify(event, flags)
      return
    end

    if not AsioEvent.disposable(flags) then
      _fired = true
      _tcp_connection._event_notify(event, flags)
      return
    end

    // This notification arrives only if the timer was unsubscribed.
    _h.assert_true(_fired, _action + ": no timer notification came first")
    _tcp_connection._event_notify(event, flags)
    // The runtime reports this value for an event the actor does not own,
    // which is the case once the event is destroyed.
    _h.assert_eq[U32](
      U32.max_value(),
      _PonyAsio.event_fd(event),
      _action + ": after destroy")
    _timer = AsioEvent.none()
    _h.complete_action(_action)

  be dispose() =>
    if not _timer.is_null() then
      _PonyAsio.unsubscribe(_timer)
    end
