use "pony_test"

class \nodoc\ iso _TestPlaceholderClosesReplacedOpenConnection is UnitTest
  """
  A client actor assigns `TCPConnection.none()` over its connection while the
  connection is open. When the server then sends data, the placeholder gets
  the readiness notification and closes the client's socket, so the server's
  connection closes.
  """
  fun name(): String => "net/PlaceholderClosesReplacedOpenConnection"

  fun apply(h: TestHelper) =>
    h.expect_action("server closed")
    h.dispose_when_done(_TestReplacedConnectionListener(h))
    h.long_test(5_000_000_000)

actor \nodoc\ _TestReplacedConnectionClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _listener: _TestReplacedConnectionListener

  new create(port: String,
    listener: _TestReplacedConnectionListener,
    h: TestHelper)
  =>
    _h = h
    _listener = listener
    _tcp_connection =
      TCPConnection.client(
        TCPConnectAuth(_h.env.root),
        "127.0.0.1",
        port,
        "",
        this,
        this where ip_version = IP4)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connected() =>
    _tcp_connection = TCPConnection.none()
    _listener.client_replaced()

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("client could not connect")
    _h.complete(false)

actor \nodoc\ _TestReplacedConnectionServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  var _started: Bool = false
  var _send_wanted: Bool = false

  new create(fd: U32, h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(_h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  be send_data() =>
    _send_wanted = true
    _send_if_ready()

  fun ref _on_started() =>
    _started = true
    _send_if_ready()

  fun ref _send_if_ready() =>
    if _started and _send_wanted then
      _send_wanted = false
      _tcp_connection.send("data")
    end

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server could not start")
    _h.complete(false)

  fun ref _on_closed() =>
    _h.complete_action("server closed")

actor \nodoc\ _TestReplacedConnectionListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  var _client: (_TestReplacedConnectionClient | None) = None
  var _client_replaced: Bool = false
  let _servers: Array[_TestReplacedConnectionServer] =
    Array[_TestReplacedConnectionServer]

  new create(h: TestHelper) =>
    _h = h
    _tcp_listener =
      TCPListener(
        TCPListenAuth(_h.env.root),
        "127.0.0.1",
        "0",
        this where ip_version = IP4)

  fun ref _listener(): TCPListener =>
    _tcp_listener

  be client_replaced() =>
    _client_replaced = true
    for server in _servers.values() do server.send_data() end

  fun ref _on_accept(fd: U32): _TestReplacedConnectionServer =>
    let server = _TestReplacedConnectionServer(fd, _h)
    _servers.push(server)
    if _client_replaced then server.send_data() end
    server

  fun ref _on_closed() =>
    match _client
    | let c: _TestReplacedConnectionClient => c.dispose()
    end
    for server in _servers.values() do server.dispose() end

  fun ref _on_listening() =>
    _client =
      _TestReplacedConnectionClient(
        _tcp_listener.local_address().port().string(), this, _h)

  fun ref _on_listen_failure() =>
    _h.fail("listen failed")
    _h.complete(false)
