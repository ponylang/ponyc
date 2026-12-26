use "pony_test"

trait \nodoc\ _FBRecvBreaksContract is TCPBackend
  """
  A server-side fake backend whose `receive` breaks the `TCPBackend.receive`
  contract. Each class below breaks it one way.
  """
  fun ref listen(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    AsioEvent.none()

  fun ref accept(event: AsioEventID): I32 => 0

  fun ref _runtime(): RuntimeBackend
    """
    The runtime backend that closes the fake server's real socket.
    """

  fun ref close(fd: U32) => _runtime().close(fd)

  fun ref connect(
    host: String,
    port: String,
    from: String,
    asio_flags: U32,
    ip_version: IPVersion = DualStack)
    : Array[AsioEventID]
  =>
    Array[AsioEventID]

  fun ref keepalive(fd: U32, secs: U32) => None

  fun ref peername(fd: U32, ip: NetAddress tag): Bool => false

  fun ref shutdown(fd: U32) => None

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool => false

  fun is_socket_connected(fd: U32): Bool => false

  fun ref writev_max(): I32 => 1024

  fun ref sendv(event: AsioEventID,
    data: Array[ByteSeq] box,
    from: USize,
    count: USize,
    first_buffer_byte_offset: USize = 0)
    : (SocketResult, USize)
  =>
    (SocketResultOk, 0)

class \nodoc\ _FBRecvMoreThanFree is _FBRecvBreaksContract
  """
  receive: reports one byte more than the buffer had room for.
  """
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) => _real = RuntimeBackend(auth)

  fun ref _runtime(): RuntimeBackend => _real

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    (SocketResultOk, (buffer.size() - offset) + 1, consume buffer)

class \nodoc\ _FBRecvGrowsBuffer is _FBRecvBreaksContract
  """
  receive: appends one byte to the buffer and reports it.
  """
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) => _real = RuntimeBackend(auth)

  fun ref _runtime(): RuntimeBackend => _real

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    buffer.push('x')
    (SocketResultOk, 1, consume buffer)

class \nodoc\ _FBRecvShrinksBuffer is _FBRecvBreaksContract
  """
  receive: truncates the buffer at `offset` and reports one byte.
  """
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) => _real = RuntimeBackend(auth)

  fun ref _runtime(): RuntimeBackend => _real

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    buffer.truncate(offset)
    (SocketResultOk, 1, consume buffer)

class \nodoc\ _FBRecvOkZero is _FBRecvBreaksContract
  """
  receive: reports `SocketResultOk` with zero bytes.
  """
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) => _real = RuntimeBackend(auth)

  fun ref _runtime(): RuntimeBackend => _real

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    (SocketResultOk, 0, consume buffer)

class \nodoc\ iso _TestRecvMoreThanFreeCloses is UnitTest
  """
  A backend `receive` that reports more bytes than the buffer had room for
  closes the connection without delivering data.
  """
  fun name(): String => "net/RecvMoreThanFreeCloses"

  fun apply(h: TestHelper) =>
    h.expect_action("on_closed")
    h.dispose_when_done(_TestRecvBreaksContractActor[_FBRecvMoreThanFree](h))
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestRecvGrowsBufferCloses is UnitTest
  """
  A backend `receive` that changes the buffer's size closes the connection
  without delivering data.
  """
  fun name(): String => "net/RecvGrowsBufferCloses"

  fun apply(h: TestHelper) =>
    h.expect_action("on_closed")
    h.dispose_when_done(_TestRecvBreaksContractActor[_FBRecvGrowsBuffer](h))
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestRecvShrinksBufferCloses is UnitTest
  """
  A backend `receive` that shrinks the buffer closes the connection without
  delivering data.
  """
  fun name(): String => "net/RecvShrinksBufferCloses"

  fun apply(h: TestHelper) =>
    h.expect_action("on_closed")
    h.dispose_when_done(_TestRecvBreaksContractActor[_FBRecvShrinksBuffer](h))
    h.long_test(5_000_000_000)

class \nodoc\ iso _TestRecvOkZeroCloses is UnitTest
  """
  A backend `receive` that reports `SocketResultOk` with zero bytes closes the
  connection instead of reading again forever.
  """
  fun name(): String => "net/RecvOkZeroCloses"

  fun apply(h: TestHelper) =>
    h.expect_action("on_closed")
    h.dispose_when_done(_TestRecvBreaksContractActor[_FBRecvOkZero](h))
    h.long_test(5_000_000_000)

actor \nodoc\ _TestRecvBreaksContractActor[B: _FBRecvBreaksContract ref]
  is (TCPConnectionActor[B] & ServerLifecycleEventReceiver[B])
  var _tcp_connection: TCPConnection[B] = TCPConnection[B].none()
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h
    try
      let fd = _FakeServerFd()?
      _tcp_connection =
        TCPConnection[B].server(TCPServerAuth(_h.env.root), fd, this, this)
    else
      _h.fail("could not allocate socket")
      _h.complete(false)
    end

  fun ref _connection(): TCPConnection[B] =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    None

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _h.fail("_on_received fired for a receive that broke the contract")
    _h.complete(false)
    KeepReading

  fun ref _on_closed() =>
    _h.complete_action("on_closed")

  be dispose() =>
    _tcp_connection.hard_close()
