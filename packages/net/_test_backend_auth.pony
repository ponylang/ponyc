use "pony_test"

class \nodoc\ _WrappingTCPBackend is TCPBackend
  """
  A backend that makes a `RuntimeBackend` from the auth its constructor gets
  and passes every call to it.
  """
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) => _real = RuntimeBackend(auth)

  fun ref listen(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    _real.listen(host, port, ip_version)

  fun ref accept(event: AsioEventID): I32 => _real.accept(event)

  fun ref close(fd: U32) => _real.close(fd)

  fun ref connect(
    host: String,
    port: String,
    from: String,
    asio_flags: U32,
    ip_version: IPVersion = DualStack)
    : Array[AsioEventID]
  =>
    _real.connect(host, port, from, asio_flags, ip_version)

  fun ref keepalive(fd: U32, secs: U32) => _real.keepalive(fd, secs)

  fun ref peername(fd: U32, ip: NetAddress tag): Bool =>
    _real.peername(fd, ip)

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    _real.receive(event, consume buffer, offset)

  fun ref shutdown(fd: U32) => _real.shutdown(fd)

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool =>
    _real.sockname(fd, ip)

  fun ref sendv(event: AsioEventID,
    data: Array[ByteSeq] box,
    from: USize,
    count: USize,
    first_buffer_byte_offset: USize = 0)
    : (SocketResult, USize) ?
  =>
    _real.sendv(event, data, from, count, first_buffer_byte_offset)?

  fun is_socket_connected(fd: U32): Bool => _real.is_socket_connected(fd)

  fun ref writev_max(): I32 => _real.writev_max()

class \nodoc\ _WrappingUDPBackend is UDPBackend
  """
  A backend that makes a `UDPRuntimeBackend` from the auth its constructor
  gets and passes every call to it.
  """
  let _real: UDPRuntimeBackend

  new create(auth: UDPBackendAuth) => _real = UDPRuntimeBackend(auth)

  fun ref bind(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    _real.bind(host, port, ip_version)

  fun ref close(fd: U32) => _real.close(fd)

  fun ref recvfrom(event: AsioEventID,
    buffer: Array[U8] iso)
    : (SocketResult, NetAddress iso^, Array[U8] iso^)
  =>
    _real.recvfrom(event, consume buffer)

  fun ref sendto(fd: U32,
    data: ByteSeq,
    to: NetAddress box)
    : SocketResult
  =>
    _real.sendto(fd, data, to)

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool =>
    _real.sockname(fd, ip)

class \nodoc\ _WrappingConnectedUDPBackend is ConnectedUDPBackend
  """
  A backend that makes a `ConnectedUDPRuntimeBackend` from the auth its
  constructor gets and passes every call to it.
  """
  let _real: ConnectedUDPRuntimeBackend

  new create(auth: UDPBackendAuth) =>
    _real = ConnectedUDPRuntimeBackend(auth)

  fun ref bind(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    _real.bind(host, port, ip_version)

  fun ref connect(fd: U32,
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : Bool
  =>
    _real.connect(fd, host, port, ip_version)

  fun ref close(fd: U32) => _real.close(fd)

  fun ref recvfrom(event: AsioEventID,
    buffer: Array[U8] iso)
    : (SocketResult, NetAddress iso^, Array[U8] iso^)
  =>
    _real.recvfrom(event, consume buffer)

  fun ref send(fd: U32, data: ByteSeq): SocketResult => _real.send(fd, data)

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool =>
    _real.sockname(fd, ip)

  fun ref peername(fd: U32, ip: NetAddress tag): Bool =>
    _real.peername(fd, ip)

class \nodoc\ iso _TestTCPBackendsMadeFromGivenAuth is UnitTest
  """
  A TCP backend and an ASIO backend written the way a program outside this
  package writes them satisfy the traits and work end to end. Each makes the
  runtime backend from the auth its constructor gets. A listener, a client
  connection and a server connection use them to listen, connect, send and
  receive.
  """
  fun name(): String => "net/TCPBackendsMadeFromGivenAuth"

  fun apply(h: TestHelper) =>
    h.expect_action("listening")
    h.expect_action("connected")
    h.expect_action("received")
    h.dispose_when_done(_TestWrappingListener(h))
    h.long_test(5_000_000_000)

actor \nodoc\ _TestWrappingListener
  is TCPListenerActor[_WrappingTCPBackend, _RecordingAsio]
  var _tcp_listener: TCPListener[_WrappingTCPBackend, _RecordingAsio] =
    TCPListener[_WrappingTCPBackend, _RecordingAsio].none()
  let _h: TestHelper
  var _client: (_TestWrappingClient | None) = None
  let _servers: Array[_TestWrappingServer] = Array[_TestWrappingServer]

  new create(h: TestHelper) =>
    _h = h
    _tcp_listener =
      TCPListener[_WrappingTCPBackend, _RecordingAsio](
        TCPListenAuth(_h.env.root),
        "localhost",
        "0",
        this)

  fun ref _listener(): TCPListener[_WrappingTCPBackend, _RecordingAsio] =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _TestWrappingServer =>
    let server = _TestWrappingServer(fd, _h)
    _servers.push(server)
    server

  fun ref _on_closed() =>
    match _client
    | let c: _TestWrappingClient => c.dispose()
    end
    for server in _servers.values() do server.dispose() end

  fun ref _on_listening() =>
    _h.complete_action("listening")
    _client =
      _TestWrappingClient(_tcp_listener.local_address().port().string(), _h)

  fun ref _on_listen_failure() =>
    _h.fail("listen failed")
    _h.complete(false)

actor \nodoc\ _TestWrappingClient
  is (TCPConnectionActor[_WrappingTCPBackend, _RecordingAsio]
    & ClientLifecycleEventReceiver[_WrappingTCPBackend, _RecordingAsio])
  var _tcp_connection: TCPConnection[_WrappingTCPBackend, _RecordingAsio] =
    TCPConnection[_WrappingTCPBackend, _RecordingAsio].none()
  let _h: TestHelper

  new create(port: String, h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection[_WrappingTCPBackend, _RecordingAsio].client(
        TCPConnectAuth(_h.env.root),
        "localhost",
        port,
        "",
        this,
        this)

  fun ref _connection()
    : TCPConnection[_WrappingTCPBackend, _RecordingAsio]
  =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("connect failed")
    _h.complete(false)

  fun ref _on_connected() =>
    _h.complete_action("connected")
    _tcp_connection.send("Ping")

actor \nodoc\ _TestWrappingServer
  is (TCPConnectionActor[_WrappingTCPBackend, _RecordingAsio]
    & ServerLifecycleEventReceiver[_WrappingTCPBackend, _RecordingAsio])
  var _tcp_connection: TCPConnection[_WrappingTCPBackend, _RecordingAsio] =
    TCPConnection[_WrappingTCPBackend, _RecordingAsio].none()
  let _h: TestHelper

  new create(fd: U32, h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection[_WrappingTCPBackend, _RecordingAsio].server(
        TCPServerAuth(_h.env.root),
        fd,
        this,
        this)
    match MakeBufferSize(4)
    | let size: BufferSize => _tcp_connection.buffer_until(size)
    end

  fun ref _connection()
    : TCPConnection[_WrappingTCPBackend, _RecordingAsio]
  =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server start failed")
    _h.complete(false)

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _h.assert_eq[String]("Ping", String.from_array(consume data))
    _h.complete_action("received")
    KeepReading

class \nodoc\ iso _TestUDPBackendMadeFromGivenAuth is UnitTest
  """
  A UDP backend written the way a program outside this package writes one
  satisfies the trait and works end to end. It makes the runtime backend from
  the auth its constructor gets. A `UDPSocket` uses it to bind, send and
  receive.
  """
  fun name(): String => "net/UDPBackendMadeFromGivenAuth"
  fun exclusion_group(): String => "net/udp"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestWrappingUDPActor(h))

actor \nodoc\ _TestWrappingUDPActor
  is (UDPSocketActor[_WrappingUDPBackend]
    & UDPLifecycleEventReceiver[_WrappingUDPBackend])
  var _udp: UDPSocket[_WrappingUDPBackend] =
    UDPSocket[_WrappingUDPBackend].none()
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h
    _udp =
      UDPSocket[_WrappingUDPBackend](
        UDPAuth(_h.env.root),
        ifdef linux then "127.0.0.2" else "localhost" end,
        "0",
        this,
        this)

  fun ref _socket(): UDPSocket[_WrappingUDPBackend] => _udp

  fun ref _on_bound() =>
    match _udp.send_to("hello", _udp.local_address())
    | let e: SendToFailure =>
      _h.fail("send failed")
      _h.complete(false)
    end

  fun ref _on_bind_failure() =>
    _h.fail("bind failed")
    _h.complete(false)

  fun ref _on_received(data: Array[U8] iso, from: NetAddress val)
    : ReadAction
  =>
    _h.assert_eq[String]("hello", String.from_array(consume data))
    _h.complete(true)
    KeepReading

class \nodoc\ iso _TestConnectedUDPBackendMadeFromGivenAuth is UnitTest
  """
  A connected UDP backend written the way a program outside this package
  writes one satisfies the trait and works end to end. It makes the runtime
  backend from the auth its constructor gets. A `ConnectedUDPSocket` uses it
  to bind and connect.
  """
  fun name(): String => "net/ConnectedUDPBackendMadeFromGivenAuth"
  fun exclusion_group(): String => "net/udp"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestWrappingConnectedUDPActor(h))

actor \nodoc\ _TestWrappingConnectedUDPActor
  is (ConnectedUDPSocketActor[_WrappingConnectedUDPBackend]
    & ConnectedUDPLifecycleEventReceiver[_WrappingConnectedUDPBackend])
  var _udp: ConnectedUDPSocket[_WrappingConnectedUDPBackend] =
    ConnectedUDPSocket[_WrappingConnectedUDPBackend].none()
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h
    let host = ifdef linux then "127.0.0.2" else "localhost" end
    _udp =
      ConnectedUDPSocket[_WrappingConnectedUDPBackend](
        UDPAuth(_h.env.root),
        host,
        "0",
        host,
        "9",
        this,
        this)

  fun ref _socket(): ConnectedUDPSocket[_WrappingConnectedUDPBackend] => _udp

  fun ref _on_connected() =>
    _h.assert_eq[U16](9, _udp.remote_address().port())
    _h.complete(true)

  fun ref _on_bind_failure() =>
    _h.fail("bind failed")
    _h.complete(false)

  fun ref _on_connect_failure() =>
    _h.fail("connect failed")
    _h.complete(false)

class \nodoc\ iso _TestBackendAuthSources is UnitTest
  """
  Each backend auth can be made from each auth its docstring names. The test
  passes if it compiles.
  """
  fun name(): String => "net/BackendAuthSources"

  fun apply(h: TestHelper) =>
    let root = h.env.root
    let net_auth = NetAuth(root)

    TCPBackendAuth(root)
    TCPBackendAuth(net_auth)
    TCPBackendAuth(TCPAuth(root))

    UDPBackendAuth(root)
    UDPBackendAuth(net_auth)
    UDPBackendAuth(UDPAuth(root))

    AsioBackendAuth(root)
    AsioBackendAuth(net_auth)
    AsioBackendAuth(TCPAuth(root))
    AsioBackendAuth(UDPAuth(root))

class \nodoc\ iso _TestPlaceholderAddressReadsAndHardClose is UnitTest
  """
  A `none()` placeholder has no backend. These calls on one return without
  ending the program, and the addresses are not set:

  - `TCPListener.local_address`
  - `TCPConnection.local_address`, `remote_address` and `hard_close`
  - `UDPSocket.local_address`
  - `ConnectedUDPSocket.local_address` and `remote_address`
  """
  fun name(): String => "net/PlaceholderAddressReadsAndHardClose"

  fun apply(h: TestHelper) =>
    let listener = TCPListener.none()
    h.assert_eq[U16](0, listener.local_address().port(), "listener")

    let conn = TCPConnection.none()
    h.assert_eq[U16](0, conn.local_address().port(), "connection local")
    h.assert_eq[U16](0, conn.remote_address().port(), "connection remote")
    conn.hard_close()
    h.assert_true(conn.is_closed(), "connection closed")

    let udp = UDPSocket.none()
    h.assert_eq[U16](0, udp.local_address().port(), "UDP")

    let connected = ConnectedUDPSocket.none()
    h.assert_eq[U16](0, connected.local_address().port(), "connected UDP local")
    h.assert_eq[U16](
      0,
      connected.remote_address().port(),
      "connected UDP remote")
