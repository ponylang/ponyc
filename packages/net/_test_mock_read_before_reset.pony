use "pony_test"

class \nodoc\ _FAResetAfterAnswer is AsioBackend
  """
  Reports an event with `flags` the first time that the connection waits until
  it can write.
  """
  var flags: U32 = 0
  var _target: (_AsioEventInjectable tag | None) = None
  var _main_event: AsioEventID = AsioEvent.none()
  var _fd: U32 = 0
  var _disposed: Bool = false

  new create(auth: AsioBackendAuth) => None

  fun ref set_target(target: _AsioEventInjectable tag) =>
    _target = target

  fun ref create_event(fd: U32): AsioEventID =>
    _fd = fd
    _main_event = _SyntheticEvent()
    _main_event

  fun ref destroy(event: AsioEventID) => None

  fun ref unsubscribe(event: AsioEventID) =>
    _disposed = true
    _inject(event, AsioEvent.dispose())

  fun ref resubscribe_read(event: AsioEventID) => None

  fun ref resubscribe_write(event: AsioEventID) =>
    if flags != 0 then _inject(event, flags = 0) end

  fun _inject(event: AsioEventID, flags': U32) =>
    match _target
    | let t: _AsioEventInjectable tag => t._inject_asio_event(event, flags')
    end

  fun ref create_timer_event(nsec: U64): AsioEventID => _SyntheticEvent()
  fun ref set_timer(event: AsioEventID, nsec: U64) => None
  fun ref set_readable(event: AsioEventID) => None
  fun ref set_unreadable(event: AsioEventID) => None
  fun ref set_writeable(event: AsioEventID) => None
  fun ref set_unwriteable(event: AsioEventID) => None
  fun ref event_fd(event: AsioEventID): U32 => _fd
  fun ref get_disposable(event: AsioEventID): Bool => _disposed

class \nodoc\ _FBResetAfterAnswer is TCPBackend
  """
  A socket whose peer has answered and then reset the connection. The answer
  can be read once a send has failed, in two pieces. After that, reads fail too,
  or find nothing with `retry_read`. With `request`, there is one read before
  that.
  """
  var request: Bool = false
  var retry_send: Bool = false
  var retry_read: Bool = false
  var found_nothing: Bool = false
  var good_sends: USize = 0
  var _answer: USize = 0

  new create(auth: TCPBackendAuth) => None

  fun ref listen(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    AsioEvent.none()

  fun ref accept(event: AsioEventID): I32 => 0

  fun ref close(fd: U32) =>
    if fd != _SyntheticFd() then
      @pony_os_socket_close(fd)
    end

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
  fun ref writev_max(): I32 => 1

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    let data =
      if request then
        request = false
        "request"
      elseif _answer == 0 then
        found_nothing = true
        return (SocketResultRetry, 0, consume buffer)
      elseif _answer == 1 then
        _answer = 2
        "ans"
      elseif _answer == 2 then
        _answer = 3
        "wer"
      elseif retry_read then
        return (SocketResultRetry, 0, consume buffer)
      else
        return (SocketResultError, 0, consume buffer)
      end

    try
      for (i, c) in data.array().pairs() do buffer(offset + i)? = c end
      (SocketResultOk, data.size(), consume buffer)
    else
      (SocketResultError, 0, consume buffer)
    end

  fun ref sendv(event: AsioEventID,
    data: Array[ByteSeq] box,
    from: USize,
    count: USize,
    first_buffer_byte_offset: USize = 0)
    : (SocketResult, USize) ?
  =>
    if retry_send then
      retry_send = false
      return (SocketResultRetry, 0)
    end
    if good_sends > 0 then
      good_sends = good_sends - 1
      return (SocketResultOk, data(from)?.size() - first_buffer_byte_offset)
    end
    _answer = 1
    error

// The send fails when the application makes it.
primitive \nodoc\ _TestResetSend
// The send fails when the socket gets writeable again.
primitive \nodoc\ _TestResetWriteEvent
// As above, and the same event says that the socket is readable.
primitive \nodoc\ _TestResetReadWriteEvent
// The application sends while it handles what it received.
primitive \nodoc\ _TestResetInReceived
// A read has found nothing before the send fails, so the connection waits for
// an event to read.
primitive \nodoc\ _TestResetAfterRead
// Reading finds nothing after the answer, and no error.
primitive \nodoc\ _TestResetRetry
// The application yields after each part of the answer.
primitive \nodoc\ _TestResetYield
// The send fails after the application has called `close()`.
primitive \nodoc\ _TestResetClosing
// The application calls `close()` right after the send that fails.
primitive \nodoc\ _TestResetThenClose
// Two sends are queued. The first one is done, and the second one fails. In
// `_on_sent` for the first one, the application sends again.
primitive \nodoc\ _TestResetNested
// The connection is muted when the send fails, so it drops the answer.
primitive \nodoc\ _TestResetMuted
// The application mutes the connection after the first half of the answer.
primitive \nodoc\ _TestResetMutedLater

type _TestResetHow is
  ( _TestResetSend
  | _TestResetWriteEvent
  | _TestResetReadWriteEvent
  | _TestResetInReceived
  | _TestResetAfterRead
  | _TestResetRetry
  | _TestResetYield
  | _TestResetClosing
  | _TestResetThenClose
  | _TestResetNested
  | _TestResetMuted
  | _TestResetMutedLater )

class \nodoc\ iso _TestReadBeforeReset is UnitTest
  """
  When a send fails because the peer has reset the connection, the application
  gets what the peer sent before that, and then `_on_closed`.
  """
  let _how: _TestResetHow

  new iso create(how: _TestResetHow) =>
    _how = how

  fun name(): String =>
    "net/mock/ReadBeforeReset/" +
      match \exhaustive\ _how
      | _TestResetSend => "send"
      | _TestResetWriteEvent => "write_event"
      | _TestResetReadWriteEvent => "read_write_event"
      | _TestResetInReceived => "in_received"
      | _TestResetAfterRead => "after_read"
      | _TestResetRetry => "retry"
      | _TestResetYield => "yield"
      | _TestResetClosing => "closing"
      | _TestResetThenClose => "then_close"
      | _TestResetNested => "nested"
      | _TestResetMuted => "muted"
      | _TestResetMutedLater => "muted_later"
      end

  fun apply(h: TestHelper) =>
    h.dispose_when_done(_TestReadBeforeResetActor(_how, h))
    h.long_test(5_000_000_000)

actor \nodoc\ _TestReadBeforeResetActor
  is (TCPConnectionActor[_FBResetAfterAnswer, _FAResetAfterAnswer]
    & ServerLifecycleEventReceiver[_FBResetAfterAnswer, _FAResetAfterAnswer]
    & _AsioEventInjectable)
  var _tcp_connection:
    TCPConnection[_FBResetAfterAnswer, _FAResetAfterAnswer] =
      TCPConnection[_FBResetAfterAnswer, _FAResetAfterAnswer].none()
  let _how: _TestResetHow
  let _h: TestHelper
  var _received: String = ""
  var _failed_sends: USize = 0
  var _closed: Bool = false

  new create(how: _TestResetHow, h: TestHelper) =>
    _how = how
    _h = h
    _tcp_connection =
      TCPConnection[_FBResetAfterAnswer, _FAResetAfterAnswer].server(
        TCPServerAuth(_h.env.root),
        _SyntheticFd(),
        this,
        this)
    _tcp_connection._asio_ops().set_target(this)

  fun ref _connection()
    : TCPConnection[_FBResetAfterAnswer, _FAResetAfterAnswer]
  =>
    _tcp_connection

  be _inject_asio_event(event: AsioEventID, flags: U32) =>
    _connection()._event_notify(event, flags)

  fun ref _on_start_failure(reason: StartFailureReason) => None

  fun ref _on_started() =>
    match _how
    | _TestResetAfterRead =>
      // The connection reads for the first time in a turn after this one.
      _send_later(2)
      return
    | _TestResetRetry => _tcp_connection._tcp_ops().retry_read = true
    | _TestResetWriteEvent | _TestResetClosing =>
      _tcp_connection._tcp_ops().retry_send = true
      _tcp_connection._asio_ops().flags = AsioEvent.write()
    | _TestResetNested =>
      _tcp_connection._tcp_ops().retry_send = true
      _tcp_connection._tcp_ops().good_sends = 1
      _tcp_connection._asio_ops().flags = AsioEvent.write()
    | _TestResetReadWriteEvent =>
      _tcp_connection._tcp_ops().retry_send = true
      _tcp_connection._asio_ops().flags = AsioEvent.read_write()
    | _TestResetInReceived =>
      _tcp_connection._tcp_ops().request = true
      return
    | _TestResetMuted => _tcp_connection.mute()
    end
    _tcp_connection.send("hello")
    _h.assert_eq[Bool](_how is _TestResetMuted, _closed)
    match _how
    | _TestResetClosing | _TestResetThenClose => _tcp_connection.close()
    end

  be _send_later(turns: USize) =>
    if turns > 0 then
      _send_later(turns - 1)
    else
      _h.assert_true(_tcp_connection._tcp_ops().found_nothing, "no read yet")
      _tcp_connection.send("hello")
      _h.assert_false(_closed)
    end

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    let text = String.from_iso_array(consume data)
    if text == "request" then
      _tcp_connection.send("hello")
      match _tcp_connection.send("more")
      | SendErrorNotConnected => None
      else
        _h.fail("a send after the failed one should not be accepted")
      end
    else
      _received = _received + consume text
      if _how is _TestResetMutedLater then _tcp_connection.mute() end
    end
    if _how is _TestResetYield then YieldReading else KeepReading end

  fun ref _on_unthrottled() =>
    if _how is _TestResetNested then _tcp_connection.send("second") end

  fun ref _on_sent(token: SendToken) =>
    _h.assert_true(_how is _TestResetNested)
    _tcp_connection.send("third")

  fun ref _on_send_failed(token: SendToken) =>
    _failed_sends = _failed_sends + 1

  fun ref _on_closed() =>
    _closed = true
    let expected =
      match _how
      | _TestResetMuted => ""
      | _TestResetMutedLater => "ans"
      else
        "answer"
      end
    _h.assert_eq[String](expected, _received)
    _check_failed_sends()

  be _check_failed_sends() =>
    // `_on_send_failed` comes in a turn of its own, after `_on_closed`.
    _h.assert_eq[USize](
      if _how is _TestResetNested then 2 else 1 end, _failed_sends)
    _h.complete(true)

  be dispose() =>
    _tcp_connection.hard_close()
