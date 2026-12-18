use "constrained_types"
use "pony_test"

class \nodoc\ iso _TestRuntimeBackendReceiveOffsetPastEnd is UnitTest
  """
  `receive` returns `SocketResultError` and the buffer unchanged when
  `offset` is at or past the end of the buffer's bytes, even when the offset
  is still inside the buffer's allocation, and it makes no system call. The
  socket is a bound UDP socket holding one datagram. A `receive` that made the
  system call would take the datagram, so the test reads it afterward.
  """
  fun name(): String => "net/RuntimeBackendReceiveOffsetPastEnd"

  fun exclusion_group(): String => "net/udp"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_ReceiveOffsetPastEndSocket(h))

actor \nodoc\ _ReceiveOffsetPastEndSocket is AsioEventNotify
  """
  Binds a UDP socket on loopback and sends one datagram to itself. Once the
  datagram is readable, calls `RuntimeBackend.receive` with offsets at and
  past the end of a buffer, then reads the datagram and closes the socket.
  """
  let _h: TestHelper
  let _udp: UDPRuntimeBackend
  let _tcp: RuntimeBackend
  var _event: AsioEventID = AsioEvent.none()
  var _fd: U32 = -1
  var _checked: Bool = false
  var _closed: Bool = false

  new create(h: TestHelper) =>
    _h = h
    _udp = UDPRuntimeBackend(UDPBackendAuth(h.env.root))
    _tcp = RuntimeBackend(TCPBackendAuth(h.env.root))
    let host = ifdef linux then "127.0.0.2" else "127.0.0.1" end
    _event = _udp.bind(host, "0", IP4)
    if _event.is_null() then
      _h.fail("bind failed")
      _h.complete(false)
      return
    end
    _fd = _PonyAsio.event_fd(_event)

    let addr: NetAddress ref = NetAddress
    if not _udp.sockname(_fd, addr) then
      _fail("sockname failed")
      return
    end
    if _udp.sendto(_fd, "x", addr) isnt SocketResultOk then
      _fail("send failed")
    end

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if (event is _event) and AsioEvent.readable(flags) and (not _checked) then
      _check()
    end

    if AsioEvent.disposable(flags) then
      _PonyAsio.destroy(event)
      if event is _event then
        _event = AsioEvent.none()
        _h.complete(_checked)
      end
    end

  fun ref _check() =>
    for offset in [as USize: 3; 4].values() do
      // 3 bytes in an allocation of at least 16, so both offsets are inside
      // the allocation but not below the size.
      let start: Array[U8] iso = recover Array[U8](16) .> append([1; 2; 3]) end
      _h.assert_true(start.space() > 4)
      (let result, let n, let back) =
        _tcp.receive(_event, consume start, offset)
      _h.assert_is[SocketResult](
        SocketResultError,
        result,
        "offset " + offset.string())
      _h.assert_eq[USize](0, n, "offset " + offset.string())
      let got: Array[U8] = consume back
      _h.assert_array_eq[U8]([1; 2; 3], got, "offset " + offset.string())
    end

    (let read_result, let read_count, _) =
      _tcp.receive(_event, recover Array[U8].init(0, 8) end, 0)
    if read_result is SocketResultRetry then
      // Not readable yet. The next readable notification repeats the checks.
      // If a receive above took the datagram, none arrives and the test times
      // out.
      return
    end
    _h.assert_is[SocketResult](SocketResultOk, read_result, "datagram")
    _h.assert_eq[USize](1, read_count, "datagram size")
    _checked = true
    _close()

  fun ref _fail(msg: String) =>
    _h.fail(msg)
    _close()

  be dispose() =>
    _close()

  fun ref _close() =>
    if _closed or _event.is_null() then return end
    _closed = true
    _PonyAsio.unsubscribe(_event)
    ifdef not windows then
      _udp.close(_fd)
    end

primitive \nodoc\ _RecvfromBuffer
  """
  The buffer and datagram for the `recvfrom` tests. The buffer's size is
  `size()`, and its allocation of at least `space()` bytes is filled with
  `fill()`. The datagram is longer than the buffer's size and shorter than its
  allocation, so a receive that passes the kernel the allocation's length
  instead of the buffer's size writes past the buffer's bytes.
  """
  fun size(): USize => 8
  fun space(): USize => 64
  fun fill(): U8 => 0xEE
  fun datagram_byte(): U8 => 'A'

  fun buffer(): Array[U8] iso^ =>
    recover Array[U8].init(fill(), space()) .> truncate(size()) end

  fun datagram(): Array[U8] val =>
    recover val Array[U8].init(datagram_byte(), space() / 2) end

  fun check(h: TestHelper, result: SocketResult, back: Array[U8] iso) =>
    let got: Array[U8] ref = consume back
    h.assert_is[SocketResult](SocketResultOk, result)
    h.assert_eq[USize](size(), got.size())
    h.assert_true(got.space() >= space())
    // The array's allocation already holds `space()` bytes, so `undefined`
    // only exposes them.
    got.undefined(space())
    for (i, byte) in got.pairs() do
      let expected = if i < size() then datagram_byte() else fill() end
      h.assert_eq[U8](expected, byte, "byte " + i.string())
    end

actor \nodoc\ _RecvfromBufferReceiver is AsioEventNotify
  """
  Binds a UDP socket on loopback, sends one datagram to itself, and reads it
  with the runtime backend's `recvfrom` into `_RecvfromBuffer.buffer()`. With
  `connected`, the socket is connected to its own address, and the
  connected-UDP backend sends and reads the datagram.
  """
  let _h: TestHelper
  let _connected: Bool
  let _udp: UDPRuntimeBackend
  let _connected_udp: ConnectedUDPRuntimeBackend
  var _event: AsioEventID = AsioEvent.none()
  var _fd: U32 = -1
  var _received: Bool = false
  var _closed: Bool = false

  new create(h: TestHelper, connected: Bool) =>
    _h = h
    _connected = connected
    let auth = UDPBackendAuth(h.env.root)
    _udp = UDPRuntimeBackend(auth)
    _connected_udp = ConnectedUDPRuntimeBackend(auth)
    let host = ifdef linux then "127.0.0.2" else "127.0.0.1" end
    _event =
      if _connected then
        _connected_udp.bind(host, "0", IP4)
      else
        _udp.bind(host, "0", IP4)
      end
    if _event.is_null() then
      _h.fail("bind failed")
      _h.complete(false)
      return
    end
    _fd = _PonyAsio.event_fd(_event)

    let addr: NetAddress ref = NetAddress
    let named =
      if _connected then
        _connected_udp.sockname(_fd, addr)
      else
        _udp.sockname(_fd, addr)
      end
    if not named then
      _fail("sockname failed")
      return
    end
    let sent =
      if _connected then
        try
          (let addr_host, let addr_port) = addr.name()?
          if not _connected_udp.connect(_fd, addr_host, addr_port, IP4) then
            _fail("connect failed")
            return
          end
        else
          _fail("address name failed")
          return
        end
        _connected_udp.send(_fd, _RecvfromBuffer.datagram())
      else
        _udp.sendto(_fd, _RecvfromBuffer.datagram(), addr)
      end
    if sent isnt SocketResultOk then
      _fail("send failed")
    end

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if event isnt _event then
      if AsioEvent.disposable(flags) then
        _PonyAsio.destroy(event)
      end
      return
    end

    if AsioEvent.readable(flags) and (not _received) then
      _read()
    end

    if AsioEvent.disposable(flags) then
      _PonyAsio.destroy(event)
      _event = AsioEvent.none()
      _h.complete(_received)
    end

  fun ref _read() =>
    (let result, let back) =
      if _connected then
        (let r, _, let b) =
          _connected_udp.recvfrom(_event, _RecvfromBuffer.buffer())
        (r, consume b)
      else
        (let r, _, let b) = _udp.recvfrom(_event, _RecvfromBuffer.buffer())
        (r, consume b)
      end
    match result
    | SocketResultRetry => return
    end
    _received = true
    _RecvfromBuffer.check(_h, result, consume back)
    _close()

  fun ref _fail(msg: String) =>
    _h.fail(msg)
    _close()

  be dispose() =>
    _close()

  fun ref _close() =>
    if _closed or _event.is_null() then return end
    _closed = true
    _PonyAsio.unsubscribe(_event)
    ifdef not windows then
      if _connected then
        _connected_udp.close(_fd)
      else
        _udp.close(_fd)
      end
    end

class \nodoc\ iso _TestUDPRuntimeBackendRecvfromStaysInBuffer is UnitTest
  """
  `UDPRuntimeBackend.recvfrom` writes a datagram longer than the buffer only
  into the buffer's bytes, and leaves the rest of the buffer's allocation
  unchanged.
  """
  fun name(): String => "net/UDPRuntimeBackendRecvfromStaysInBuffer"
  fun exclusion_group(): String => "net/udp"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_RecvfromBufferReceiver(h, false))

class \nodoc\ iso _TestConnectedUDPRuntimeBackendRecvfromStaysInBuffer
  is UnitTest
  """
  `ConnectedUDPRuntimeBackend.recvfrom` writes a datagram longer than the
  buffer only into the buffer's bytes, and leaves the rest of the buffer's
  allocation unchanged.
  """
  fun name(): String => "net/ConnectedUDPRuntimeBackendRecvfromStaysInBuffer"
  fun exclusion_group(): String => "net/udp"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_RecvfromBufferReceiver(h, true))

class \nodoc\ iso _TestTCPReceiveStaysInReadBuffer is UnitTest
  """
  A connection whose read buffer's size is less than its allocation receives
  a burst many times larger than the buffer byte for byte, in order. If a
  receive passes the kernel the allocation's length instead of the buffer's
  free bytes, the connection closes early or the data doesn't match.
  """
  fun name(): String => "net/TCPReceiveStaysInReadBuffer"

  fun apply(h: TestHelper) =>
    _TCPReceiveBuffer.start(h, None)

class \nodoc\ iso _TestTCPFramedReceiveStaysInReadBuffer is UnitTest
  """
  The same burst as `_TestTCPReceiveStaysInReadBuffer`, read in frames whose
  size doesn't divide the read buffer's size. Each frame leaves bytes in the
  read buffer, so the next receive writes at a nonzero offset. If that
  receive writes from the start of the buffer, or passes the kernel the
  buffer's size instead of its free bytes, the connection closes early or the
  data doesn't match.
  """
  fun name(): String => "net/TCPFramedReceiveStaysInReadBuffer"

  fun apply(h: TestHelper) =>
    _TCPReceiveBuffer.start(h, _TCPReceiveBuffer.frame_size())

primitive \nodoc\ _TCPReceiveBuffer
  """
  The read buffer size, frame size, and burst for the TCP receive buffer
  tests.
  """
  fun read_buffer_size(): USize => 100

  fun frame_size(): USize => 60

  fun payload(): Array[U8] val =>
    // A multiple of the frame size, so every byte arrives in a frame.
    _AscendingBytes(60 * 100)

  fun start(h: TestHelper, frame: (USize | None)) =>
    let allocation = recover Array[U8] .> undefined(read_buffer_size()) end
    h.assert_true(
      allocation.space() > read_buffer_size(),
      "the read buffer's allocation isn't larger than its size")
    h.dispose_when_done(_TCPReceiveBufferListener(h, frame))
    h.long_test(5_000_000_000)

actor \nodoc\ _TCPReceiveBufferListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  var _client: (_TCPReceiveBufferClient | None) = None
  var _server: (_TCPReceiveBufferServer | None) = None
  let _h: TestHelper
  let _frame: (USize | None)

  new create(h: TestHelper, frame: (USize | None)) =>
    _h = h
    _frame = frame
    _tcp_listener =
      TCPListener(TCPListenAuth(h.env.root), "127.0.0.1", "0", this)

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _TCPReceiveBufferServer =>
    let server = _TCPReceiveBufferServer(fd, _h, _frame)
    _server = server
    server

  fun ref _on_listening() =>
    let port: String val = _tcp_listener.local_address().port().string()
    _client =
      _TCPReceiveBufferClient(TCPConnectAuth(_h.env.root), "127.0.0.1", port)

  fun ref _on_closed() =>
    match _client
    | let c: _TCPReceiveBufferClient => c.dispose()
    end
    match _server
    | let s: _TCPReceiveBufferServer => s.dispose()
    end

  fun ref _on_listen_failure() =>
    _h.fail("Unable to open listener")
    _h.complete(false)

actor \nodoc\ _TCPReceiveBufferServer is
  (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _received: Array[U8] = Array[U8]

  new create(fd: U32, h: TestHelper, frame: (USize | None)) =>
    _h = h
    match \exhaustive\ MakeReadBufferSize(_TCPReceiveBuffer.read_buffer_size())
    | let rbs: ReadBufferSize =>
      _tcp_connection =
        TCPConnection.server(
          TCPServerAuth(h.env.root), fd, this, this
          where read_buffer_size = rbs)
    | let _: ValidationFailure =>
      _h.fail("the read buffer size is invalid")
      _h.complete(false)
      return
    end
    match frame
    | let f: USize =>
      match \exhaustive\ MakeBufferSize(f)
      | let bs: BufferSize =>
        if _tcp_connection.buffer_until(bs) isnt BufferUntilSet then
          _h.fail("buffer_until wasn't set")
          _h.complete(false)
        end
      | let _: ValidationFailure =>
        _h.fail("the frame size is invalid")
        _h.complete(false)
      end
    end

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("the server connection didn't start")
    _h.complete(false)

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _received.append(consume data)
    let expected = _TCPReceiveBuffer.payload()
    if _received.size() >= expected.size() then
      _h.assert_array_eq[U8](expected, _received)
      _h.complete(true)
      _tcp_connection.close()
    end
    KeepReading

  fun ref _on_closed() =>
    if _received.size() < _TCPReceiveBuffer.payload().size() then
      _h.fail("the connection closed after " + _received.size().string() +
        " bytes")
      _h.complete(false)
    end

  be dispose() =>
    _tcp_connection.close()

actor \nodoc\ _TCPReceiveBufferClient is
  (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()

  new create(auth: TCPConnectAuth, host: String, port: String) =>
    _tcp_connection = TCPConnection.client(auth, host, port, "", this, this)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    None

  fun ref _on_connected() =>
    _tcp_connection.send(_TCPReceiveBuffer.payload())

  be dispose() =>
    _tcp_connection.close()
