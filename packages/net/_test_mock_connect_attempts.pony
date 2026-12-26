use "pony_test"

class \nodoc\ _FBTwoAttempts is TCPBackend
  """
  connect: returns two attempts. Every attempt reports that it's connected.
  """
  let attempts: Array[AsioEventID] = Array[AsioEventID]
  var close_count: USize = 0
  var shutdown_count: USize = 0

  new create(auth: TCPBackendAuth) => None

  fun ref listen(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    AsioEvent.none()

  fun ref accept(event: AsioEventID): I32 => 0

  fun ref close(fd: U32) => close_count = close_count + 1

  fun ref connect(
    host: String,
    port: String,
    from: String,
    asio_flags: U32,
    ip_version: IPVersion = DualStack)
    : Array[AsioEventID]
  =>
    attempts
      .> push(_SyntheticEvent())
      .> push(_SyntheticEvent())
    attempts.clone()

  fun ref keepalive(fd: U32, secs: U32) => None
  fun ref peername(fd: U32, ip: NetAddress tag): Bool => false
  fun ref shutdown(fd: U32) => shutdown_count = shutdown_count + 1
  fun ref sockname(fd: U32, ip: NetAddress tag): Bool => false

  fun is_socket_connected(fd: U32): Bool => true

  fun ref writev_max(): I32 => 1024

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    (SocketResultRetry, 0, consume buffer)

  fun ref sendv(event: AsioEventID,
    data: Array[ByteSeq] box,
    from: USize,
    count: USize,
    first_buffer_byte_offset: USize = 0)
    : (SocketResult, USize)
  =>
    (SocketResultRetry, 0)

class \nodoc\ _FATwoAttempts is AsioBackend
  let unsubscribed: Array[AsioEventID] = Array[AsioEventID]

  new create(auth: AsioBackendAuth) => None

  fun ref create_event(fd: U32): AsioEventID => _SyntheticEvent()
  fun ref destroy(event: AsioEventID) => None

  fun ref unsubscribe(event: AsioEventID) => unsubscribed.push(event)

  fun ref resubscribe_read(event: AsioEventID) => None
  fun ref resubscribe_write(event: AsioEventID) => None
  fun ref create_timer_event(nsec: U64): AsioEventID => _SyntheticEvent()
  fun ref set_timer(event: AsioEventID, nsec: U64) => None
  fun ref set_readable(event: AsioEventID) => None
  fun ref set_unreadable(event: AsioEventID) => None
  fun ref set_writeable(event: AsioEventID) => None
  fun ref set_unwriteable(event: AsioEventID) => None
  fun ref event_fd(event: AsioEventID): U32 => _SyntheticFd()

  fun ref get_disposable(event: AsioEventID): Bool =>
    unsubscribed.contains(event, {(a, b) => a is b })

class \nodoc\ iso _TestConnectCancelsOtherAttempts is UnitTest
  """
  When one connection attempt connects, the others are cancelled.

  The second attempt here never finishes. If it's still inflight after the
  first one connects, a graceful close waits for it and sends no FIN. A
  readiness message for the cancelled attempt that was already on its way must
  not close its fd again.
  """
  fun name(): String => "net/mock/ConnectCancelsOtherAttempts"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestConnectCancelsOtherAttemptsActor(h))

actor \nodoc\ _TestConnectCancelsOtherAttemptsActor
  is (TCPConnectionActor[_FBTwoAttempts, _FATwoAttempts]
    & ClientLifecycleEventReceiver[_FBTwoAttempts, _FATwoAttempts])
  var _tcp_connection: TCPConnection[_FBTwoAttempts, _FATwoAttempts] =
    TCPConnection[_FBTwoAttempts, _FATwoAttempts].none()
  let _h: TestHelper
  var _connected: Bool = false

  new create(h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection[_FBTwoAttempts, _FATwoAttempts].client(
        TCPConnectAuth(_h.env.root),
        "localhost",
        "80",
        "",
        this,
        this)

  fun ref _connection(): TCPConnection[_FBTwoAttempts, _FATwoAttempts] =>
    _tcp_connection

  fun ref _on_connecting(inflight_connections: U32) =>
    _h.assert_eq[U32](2, inflight_connections)
    _first_attempt_connects()

  be _first_attempt_connects() =>
    try
      let tcp = _tcp_connection._tcp_ops()
      let asio = _tcp_connection._asio_ops()
      let first = tcp.attempts(0)?
      let second = tcp.attempts(1)?

      _tcp_connection._event_notify(first, AsioEvent.write())
      _h.assert_true(_connected, "it didn't connect")
      _h.assert_false(
        asio.get_disposable(first), "the attempt that connected was cancelled")
      _h.assert_true(
        asio.get_disposable(second), "the other attempt is still inflight")

      let closed = ifdef windows then USize(0) else USize(1) end
      _h.assert_eq[USize](closed, tcp.close_count)

      _h.assert_eq[USize](0, tcp.shutdown_count)
      _tcp_connection.close()
      _h.assert_eq[USize](1, tcp.shutdown_count, "close didn't send a FIN")

      _tcp_connection._event_notify(second, AsioEvent.write())
      _h.assert_eq[USize](closed, tcp.close_count, "it was closed again")
      _h.complete(true)
    else
      _h.fail("connect wasn't called")
      _h.complete(false)
    end

  fun ref _on_connected() =>
    _connected = true

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("the connection failed")
    _h.complete(false)

  be dispose() =>
    _tcp_connection.hard_close()
