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

class \nodoc\ iso _TestConnectionStart is UnitTest
  """
  An actor closes or replaces its client connection before the connection has
  started. Only the last connection starts, once, and only if it's still open.
  """
  let _how: _TestStartHow

  new iso create(how: _TestStartHow) =>
    _how = how

  fun name(): String => "net/SocketStart/client/" + _how.name()

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestStartClientListener(h, _how))

actor \nodoc\ _TestStartClientListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _how: _TestStartHow

  new create(h: TestHelper, how: _TestStartHow) =>
    _h = h
    _how = how
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), "127.0.0.1", "0", this
        where ip_version = IP4)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): TCPConnectionActor ? => error

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    _h.dispose_when_done(_TestStartClient(_h, _how, consume port))

  fun ref _on_listen_failure() =>
    _h.fail("could not listen")
    _h.complete(false)

actor \nodoc\ _TestStartClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _how: _TestStartHow
  let _port: String
  var _starts: USize = 0

  new create(h: TestHelper, how: _TestStartHow, port: String) =>
    _h = h
    _how = how
    _port = port
    _tcp_connection = _open()
    match \exhaustive\ how
    | _TestCloseBeforeStart =>
      _tcp_connection.close()
      h.assert_true(_tcp_connection.is_closed())
    | _TestReplaceBeforeStart =>
      _tcp_connection = _open()
    | _TestCloseAndReplaceBeforeStart =>
      _tcp_connection.close()
      _tcp_connection = _open()
    | _TestPlaceholderBeforeStart =>
      _tcp_connection = TCPConnection.none()
    end
    // `_check` runs after the messages that start the connections.
    _check()

  fun ref _open(): TCPConnection =>
    TCPConnection.client(
      TCPConnectAuth(_h.env.root), "127.0.0.1", _port, "", this, this
      where ip_version = IP4)

  be _check() =>
    _h.assert_eq[USize](_how.starts(), _starts)
    _h.complete(true)

  fun ref _connection(): TCPConnection => _tcp_connection

  // A connection with only one address to try calls this once, when it starts.
  fun ref _on_connecting(inflight_connections: U32) => _starts = _starts + 1

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    if _how.starts() == 0 then _h.fail("failed without a start") end

  fun ref _on_closed() =>
    if _how.starts() == 0 then _h.fail("closed without a start") end

class \nodoc\ iso _TestServerClosedBeforeStart is UnitTest
  """
  An actor closes its server connection before the connection has started. That
  closes the socket and makes room for another connection, but the actor gets no
  callback.

  The listener looks for ended connections once per second. That is too slow for
  this many of them in the time limit, so the close has to tell the listener.
  """
  let _ssl: Bool

  new iso create(ssl: Bool) =>
    _ssl = ssl

  fun name(): String =>
    "net/SocketStart/" + if _ssl then "ssl_server" else "server" end +
      "/closed"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestClosingServerListener(h, _ssl))

actor \nodoc\ _TestClosingServerListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _ssl: Bool
  var _accepted: USize = 0

  new create(h: TestHelper, ssl: Bool) =>
    _h = h
    _ssl = ssl
    let limit =
      match MakeMaxSpawn(1)
      | let m: MaxSpawn => m
      end
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), "127.0.0.1", "0", this
        where limit = limit, ip_version = IP4)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): TCPConnectionActor =>
    _accepted = _accepted + 1
    _TestClosingServer(_h, fd, _ssl)

  be client_closed() =>
    if _accepted < 10 then
      _connect()
    else
      _h.complete(true)
    end

  fun ref _connect() =>
    let port = _tcp_listener.local_address().port().string()
    _h.dispose_when_done(_TestClosedByServer(_h, this, consume port))

  fun ref _on_listening() => _connect()

  fun ref _on_listen_failure() =>
    _h.fail("could not listen")
    _h.complete(false)

actor \nodoc\ _TestClosingServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper

  new create(h: TestHelper, fd: U32, ssl: Bool) =>
    _h = h
    let auth = TCPServerAuth(h.env.root)
    _tcp_connection =
      if ssl then
        TCPConnection.ssl_server(auth, recover SSLContext end, fd, this, this)
      else
        TCPConnection.server(auth, fd, this, this)
      end
    _tcp_connection.close()
    h.assert_true(_tcp_connection.is_closed())

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_started() => _h.fail("started")

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("start failure")

  fun ref _on_closed() => _h.fail("closed without a start")

actor \nodoc\ _TestClosedByServer
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _listener: _TestClosingServerListener

  new create(h: TestHelper,
    listener: _TestClosingServerListener,
    port: String)
  =>
    _listener = listener
    _tcp_connection =
      TCPConnection.client(
        TCPConnectAuth(h.env.root), "127.0.0.1", port, "", this, this
        where ip_version = IP4)

  fun ref _connection(): TCPConnection => _tcp_connection

  // The server can close the socket before the client finds out that it's
  // connected.
  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _listener.client_closed()

  fun ref _on_closed() => _listener.client_closed()

class \nodoc\ iso _TestConnectionPlaceholderMethods is UnitTest
  """
  An application can call the public methods of a placeholder. None of them ends
  the program.
  """
  fun name(): String => "net/SocketStart/client/placeholder_methods"

  fun apply(h: TestHelper) =>
    let c = TCPConnection.none()
    c.keepalive(10)
    c.set_nodelay(true)
    c.get_so_rcvbuf()
    c.set_so_rcvbuf(1024)
    c.get_so_sndbuf()
    c.set_so_sndbuf(1024)
    c.getsockopt(0, 0)
    c.getsockopt_u32(0, 0)
    c.setsockopt(0, 0, [0])
    c.setsockopt_u32(0, 0, 0)
    match MakeIdleTimeout(1000)
    | let t: IdleTimeout => c.idle_timeout(t)
    end
    c.idle_timeout(None)
    match MakeTimerDuration(1000)
    | let t: TimerDuration => h.assert_is[Any](SetTimerNotOpen, c.set_timer(t))
    end
    c.cancel_timer(TimerToken._create(0))
    c.set_read_buffer_minimum(DefaultReadBufferSize())
    c.resize_read_buffer(DefaultReadBufferSize())
    c.local_address()
    c.remote_address()
    c.mute()
    c.unmute()
    h.assert_is[Any](BufferUntilSet, c.buffer_until(Streaming))
    h.assert_false(c.is_closed())
    h.assert_false(c.is_writeable())
    h.assert_is[Any](
      StartTLSNotConnected, c.start_tls(recover SSLContext end))
    h.assert_is[Any](SendErrorNotConnected, c.send("data"))
    c.read_again()
    c.close()
    h.assert_true(c.is_closed())
    c.close()

    let other = TCPConnection.none()
    other.mute()
    other.close()
    h.assert_true(other.is_closed())

    let third = TCPConnection.none()
    third.hard_close()
    h.assert_true(third.is_closed())

class \nodoc\ iso _TestConnectionMethodsBeforeStart is UnitTest
  """
  A connection that hasn't started can't send or start TLS yet, and says so.
  """
  fun name(): String => "net/SocketStart/client/methods_before_start"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestEarlyClient(h))

actor \nodoc\ _TestEarlyClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection.client(
        TCPConnectAuth(h.env.root), "127.0.0.1", "9", "", this, this)
    h.assert_is[Any](SendErrorNotConnected, _tcp_connection.send("data"))
    h.assert_is[Any](
      StartTLSNotConnected, _tcp_connection.start_tls(recover SSLContext end))
    _tcp_connection.close()
    _check()

  be _check() => _h.complete(true)

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_connecting(inflight_connections: U32) => _h.fail("started")

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("failed without a start")
