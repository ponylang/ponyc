use "constrained_types"
use "pony_test"

class \nodoc\ iso _TestConnectionLimitAfterStartFailure is UnitTest
  """
  A connection whose TLS session can't start doesn't count against the
  listener's limit. The limit here is one connection, and each of three fails.
  """
  fun name(): String => "net/ConnectionLimitAfterStartFailure"

  fun apply(h: TestHelper) =>
    h.expect_action("start failure 1")
    h.expect_action("start failure 2")
    h.expect_action("start failure 3")
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestStartFailureListener(h))

actor \nodoc\ _TestStartFailureListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  // A disposed context can't create a session.
  let _ctx: SSLContext val = recover SSLContext .> dispose() end
  let _servers: Array[_TestStartFailureServer] = Array[_TestStartFailureServer]
  let _clients: Array[_TestStartFailureClient] = Array[_TestStartFailureClient]

  new create(h: TestHelper) =>
    _h = h
    match \exhaustive\ MakeMaxSpawn(1)
    | let one: MaxSpawn =>
      _tcp_listener =
        TCPListener(
          TCPListenAuth(h.env.root),
          "127.0.0.1",
          "0",
          this
          where ip_version = IP4, limit = one)
    | let _: ValidationFailure =>
      h.fail("couldn't make a limit of 1")
    end

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _TestStartFailureServer =>
    let server = _TestStartFailureServer(_h, _ctx, fd, _servers.size() + 1)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port: String val = _tcp_listener.local_address().port().string()
    var i: USize = 0
    while i < 3 do
      _clients.push(_TestStartFailureClient(_h, port))
      i = i + 1
    end

  fun ref _on_listen_failure() =>
    _h.fail("Unable to open listener")
    _h.complete(false)

  fun ref _on_closed() =>
    for client in _clients.values() do client.dispose() end
    for server in _servers.values() do server.dispose() end

actor \nodoc\ _TestStartFailureServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _number: USize

  new create(h: TestHelper, ctx: SSLContext val, fd: U32, number: USize) =>
    _h = h
    _number = number
    _tcp_connection =
      TCPConnection.ssl_server(TCPServerAuth(h.env.root), ctx, fd, this, this)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_started() =>
    _h.fail("a connection without a TLS session started")

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.complete_action("start failure " + _number.string())

actor \nodoc\ _TestStartFailureClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()

  new create(h: TestHelper, port: String) =>
    _tcp_connection =
      TCPConnection.client(
        TCPConnectAuth(h.env.root),
        "127.0.0.1",
        port,
        "",
        this,
        this
        where ip_version = IP4)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    None

class \nodoc\ iso _TestListenerToldOfEarlyDispose is UnitTest
  """
  A connection that is closed before it has initialized tells its listener once
  that it ended.
  """
  fun name(): String => "net/ListenerToldOfEarlyDispose"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    _TestEarlyDisposeServer(h, _TestEarlyDisposeListener(h))

actor \nodoc\ _TestEarlyDisposeListener is TCPListenerActor
  let _h: TestHelper
  var _tcp_listener: TCPListener = TCPListener.none()
  var _ended: USize = 0

  new create(h: TestHelper) =>
    _h = h

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _TestEarlyDisposeServer =>
    _TestEarlyDisposeServer(_h, this)

  be _connection_closed(spawn: _Spawn) =>
    _ended = _ended + 1

  be check() =>
    _h.assert_eq[USize](1, _ended)
    _h.complete(true)

actor \nodoc\ _TestEarlyDisposeServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper

  new create(h: TestHelper, listener: _TestEarlyDisposeListener) =>
    _h = h
    // The message that initializes the connection comes after this constructor.
    // The connection never uses the fd.
    _tcp_connection =
      TCPConnection.server(
        TCPServerAuth(h.env.root), U32.max_value(), this, this)
    _tcp_connection
      .> _register_spawner(listener, (0, U32.max_value(), 1))
      .> hard_close()
    _report(listener)

  be _report(listener: _TestEarlyDisposeListener) =>
    // After the message that initializes the connection.
    listener.check()

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_started() =>
    _h.fail("a closed connection started")

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("a closed connection failed to start")

class \nodoc\ iso _TestListenerToldOfStartFailure is UnitTest
  """
  A connection whose TLS session can't start sends `_connection_closed` to its
  listener once, without a check.
  """
  fun name(): String => "net/ListenerToldOfStartFailure"

  fun apply(h: TestHelper) ? =>
    let fd = _FakeServerFd()?
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      _TestFailedStartServer(h, _TestEarlyDisposeListener(h), fd))

actor \nodoc\ _TestFailedStartServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _listener: _TestEarlyDisposeListener

  new create(h: TestHelper, listener: _TestEarlyDisposeListener, fd: U32) =>
    _h = h
    _listener = listener
    // A disposed context can't create a session.
    let ctx: SSLContext val = recover SSLContext .> dispose() end
    _tcp_connection =
      TCPConnection.ssl_server(TCPServerAuth(h.env.root), ctx, fd, this, this)
    _tcp_connection._register_spawner(listener, (0, fd, 1))

  be _report() => _listener.check()

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_started() =>
    _h.fail("a connection without a TLS session started")

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _report()
