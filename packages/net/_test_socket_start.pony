use "pony_test"

class \nodoc\ iso _TestListenerClosedBeforeStart is UnitTest
  """
  A listener that is closed before it has started doesn't listen, and its actor
  gets no callback.
  """
  fun name(): String => "net/SocketStart/listener/closed"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestStartListener(h, _TestCloseBeforeStart))

class \nodoc\ iso _TestListenerPlaceholderClose is UnitTest
  """
  Closing a placeholder does nothing.
  """
  fun name(): String => "net/SocketStart/listener/close_placeholder"

  fun apply(h: TestHelper) =>
    TCPListener.none().close()

class \nodoc\ iso _TestListenerReplacedStartFails is UnitTest
  """
  If the new listener of an actor can't listen, it doesn't try again when the
  second message to start arrives.
  """
  fun name(): String => "net/SocketStart/listener/replaced_by_failing"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    _TestStartFailingListener(h)

class \nodoc\ iso _TestReplacedBeforeStart is UnitTest
  """
  An actor replaces its socket before the socket has started. The new socket
  starts once. A placeholder doesn't start.
  """
  let _kind: _TestStartKind
  let _how: _TestReplaceBeforeStartHow

  new iso create(kind: _TestStartKind, how: _TestReplaceBeforeStartHow) =>
    _kind = kind
    _how = how

  fun name(): String =>
    "net/SocketStart/" + _kind.name() + "/" + _how.name()

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    match \exhaustive\ _kind
    | _TestStartKindListener =>
      h.dispose_when_done(_TestStartListener(h, _how))
    | _TestStartKindUDP =>
      h.dispose_when_done(_TestStartUDP(h, _how))
    | _TestStartKindConnectedUDP =>
      h.dispose_when_done(_TestStartConnectedUDP(h, _how))
    end

primitive \nodoc\ _TestStartKindListener
  fun name(): String => "listener"

primitive \nodoc\ _TestStartKindUDP
  fun name(): String => "udp"

primitive \nodoc\ _TestStartKindConnectedUDP
  fun name(): String => "connected_udp"

type _TestStartKind is
  (_TestStartKindListener | _TestStartKindUDP | _TestStartKindConnectedUDP)

primitive \nodoc\ _TestCloseBeforeStart
  fun name(): String => "closed"
  fun starts(): USize => 0

primitive \nodoc\ _TestReplaceBeforeStart
  fun name(): String => "replaced_by_new"
  fun starts(): USize => 1

primitive \nodoc\ _TestCloseAndReplaceBeforeStart
  fun name(): String => "new_after_close"
  fun starts(): USize => 1

primitive \nodoc\ _TestPlaceholderBeforeStart
  fun name(): String => "replaced_by_placeholder"
  fun starts(): USize => 0

type _TestReplaceBeforeStartHow is
  ( _TestReplaceBeforeStart
  | _TestCloseAndReplaceBeforeStart
  | _TestPlaceholderBeforeStart )

type _TestStartHow is (_TestCloseBeforeStart | _TestReplaceBeforeStartHow)

actor \nodoc\ _TestStartListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _how: _TestStartHow
  var _starts: USize = 0

  new create(h: TestHelper, how: _TestStartHow) =>
    _h = h
    _how = how
    _tcp_listener = _open()
    match \exhaustive\ how
    | _TestCloseBeforeStart =>
      _tcp_listener.close()
    | _TestReplaceBeforeStart =>
      _tcp_listener = _open()
    | _TestCloseAndReplaceBeforeStart =>
      _tcp_listener.close()
      _tcp_listener = _open()
    | _TestPlaceholderBeforeStart =>
      _tcp_listener = TCPListener.none()
    end
    // `_check` runs after the messages that start the listeners.
    _check()

  fun ref _open(): TCPListener =>
    TCPListener(
      TCPListenAuth(_h.env.root), "127.0.0.1", "0", this where ip_version = IP4)

  be _check() =>
    _h.assert_eq[USize](_how.starts(), _starts)
    _h.complete(true)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): TCPConnectionActor ? => error

  fun ref _on_listening() => _starts = _starts + 1

  fun ref _on_listen_failure() => _h.fail("could not listen")

  fun ref _on_closed() =>
    if _how.starts() == 0 then _h.fail("closed without a start") end

actor \nodoc\ _TestStartFailingListener is TCPListenerActor[_FBListenFail]
  var _tcp_listener: TCPListener[_FBListenFail] =
    TCPListener[_FBListenFail].none()
  let _h: TestHelper
  var _failures: USize = 0

  new create(h: TestHelper) =>
    _h = h
    _tcp_listener = _open()
    _tcp_listener = _open()
    // `_check` runs after the messages that start the listeners.
    _check()

  fun ref _open(): TCPListener[_FBListenFail] =>
    TCPListener[_FBListenFail](
      TCPListenAuth(_h.env.root), "127.0.0.1", "0", this)

  be _check() =>
    _h.assert_eq[USize](1, _failures)
    _h.complete(true)

  fun ref _listener(): TCPListener[_FBListenFail] => _tcp_listener

  fun ref _on_accept(fd: U32): TCPConnectionActor[_FBListenFail] ? => error

  fun ref _on_listening() => _h.fail("listening")

  fun ref _on_listen_failure() => _failures = _failures + 1

actor \nodoc\ _TestStartUDP is (UDPSocketActor & UDPLifecycleEventReceiver)
  var _udp: UDPSocket = UDPSocket.none()
  let _h: TestHelper
  let _how: _TestReplaceBeforeStartHow
  var _starts: USize = 0

  new create(h: TestHelper, how: _TestReplaceBeforeStartHow) =>
    _h = h
    _how = how
    _udp = _open()
    match \exhaustive\ how
    | _TestReplaceBeforeStart =>
      _udp = _open()
    | _TestCloseAndReplaceBeforeStart =>
      _udp.close()
      _udp = _open()
    | _TestPlaceholderBeforeStart =>
      _udp = UDPSocket.none()
    end
    // `_check` runs after the messages that start the sockets.
    _check()

  fun ref _open(): UDPSocket =>
    UDPSocket(
      UDPAuth(_h.env.root),
      "127.0.0.1",
      "0",
      this,
      this
      where ip_version = IP4)

  be _check() =>
    _h.assert_eq[USize](_how.starts(), _starts)
    _h.complete(true)

  fun ref _socket(): UDPSocket => _udp

  fun ref _on_bound() => _starts = _starts + 1

  fun ref _on_bind_failure() => _h.fail("could not bind")

actor \nodoc\ _TestStartConnectedUDP
  is (ConnectedUDPSocketActor & ConnectedUDPLifecycleEventReceiver)
  var _udp: ConnectedUDPSocket = ConnectedUDPSocket.none()
  let _h: TestHelper
  let _how: _TestReplaceBeforeStartHow
  var _starts: USize = 0

  new create(h: TestHelper, how: _TestReplaceBeforeStartHow) =>
    _h = h
    _how = how
    _udp = _open()
    match \exhaustive\ how
    | _TestReplaceBeforeStart =>
      _udp = _open()
    | _TestCloseAndReplaceBeforeStart =>
      _udp.close()
      _udp = _open()
    | _TestPlaceholderBeforeStart =>
      _udp = ConnectedUDPSocket.none()
    end
    // `_check` runs after the messages that start the sockets.
    _check()

  fun ref _open(): ConnectedUDPSocket =>
    // The test sends nothing, so nothing has to be bound to the peer's port.
    ConnectedUDPSocket(
      UDPAuth(_h.env.root),
      "127.0.0.1",
      "0",
      "127.0.0.1",
      "9",
      this,
      this
      where ip_version = IP4)

  be _check() =>
    _h.assert_eq[USize](_how.starts(), _starts)
    _h.complete(true)

  fun ref _socket(): ConnectedUDPSocket => _udp

  fun ref _on_connected() => _starts = _starts + 1

  fun ref _on_bind_failure() => _h.fail("could not bind")

  fun ref _on_connect_failure() => _h.fail("could not connect")
