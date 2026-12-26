use "files"
use "pony_test"

class \nodoc\ iso _TestIdleTimeoutWhileClosing is UnitTest
  """
  The peer stops reading and never closes its side. A connection that is
  closing gets the idle timeout and then closes, although `close()` in
  `_on_idle_timeout` has no effect anymore.
  """
  let _how: _TestIdleClosingHow

  new iso create(how: _TestIdleClosingHow) =>
    _how = how

  fun name(): String =>
    "net/IdleTimeoutWhileClosing/" +
      match \exhaustive\ _how
      | _TestIdleClosingEmpty => "nothing_queued"
      | _TestIdleClosingQueued => "queued"
      | _TestIdleClosingSetLater => "set_after_close"
      | _TestIdleClosingDisabled => "disabled"
      | _TestIdleClosingExtended => "extended"
      | _TestIdleClosingCloseNotify => "close_notify"
      end

  fun apply(h: TestHelper) ? =>
    let sslctx =
      match _how
      | _TestIdleClosingCloseNotify =>
        recover val
          SSLContext
            .> set_authority(
              FilePath(FileAuth(h.env.root), "assets/cert.pem"))?
            .> set_cert(
              FilePath(FileAuth(h.env.root), "assets/cert.pem"),
              FilePath(FileAuth(h.env.root), "assets/key.pem"))?
            .> set_client_verify(false)
            .> set_server_verify(false)
        end
      end
    h.long_test(10_000_000_000)
    h.dispose_when_done(_TestIdleClosingListener(_how, sslctx, h))

// The connection closes with an empty write queue.
primitive \nodoc\ _TestIdleClosingEmpty
// The connection closes with more in its write queue than the peer takes.
primitive \nodoc\ _TestIdleClosingQueued
// The timeout is set when the connection is closing already.
primitive \nodoc\ _TestIdleClosingSetLater
// `_on_idle_timeout` disables the timeout, so the connection stays.
primitive \nodoc\ _TestIdleClosingDisabled
// `_on_idle_timeout` sets the timeout again the first time, so the connection
// stays until the second time.
primitive \nodoc\ _TestIdleClosingExtended
// The connection closes because the peer sends `close_notify`.
primitive \nodoc\ _TestIdleClosingCloseNotify

type _TestIdleClosingHow is
  ( _TestIdleClosingEmpty
  | _TestIdleClosingQueued
  | _TestIdleClosingSetLater
  | _TestIdleClosingDisabled
  | _TestIdleClosingExtended
  | _TestIdleClosingCloseNotify )

actor \nodoc\ _TestIdleClosingListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _how: _TestIdleClosingHow
  let _sslctx: (SSLContext val | None)
  let _h: TestHelper

  new create(
    how: _TestIdleClosingHow,
    sslctx: (SSLContext val | None),
    h: TestHelper)
  =>
    _how = how
    _sslctx = sslctx
    _h = h
    _tcp_listener =
      TCPListener(TCPListenAuth(h.env.root), "localhost", "0", this)

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _TestIdleClosingServer =>
    let server = _TestIdleClosingServer(fd, _sslctx, _h)
    _h.dispose_when_done(server)
    server

  fun ref _on_listening() =>
    let port: String val = _tcp_listener.local_address().port().string()
    _h.dispose_when_done(_TestIdleClosingClient(port, _how, _sslctx, _h))

  fun ref _on_listen_failure() =>
    _h.fail("couldn't listen")
    _h.complete(false)

actor \nodoc\ _TestIdleClosingServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _tls: Bool

  new create(fd: U32, sslctx: (SSLContext val | None), h: TestHelper) =>
    _tls = sslctx isnt None
    let auth = TCPServerAuth(h.env.root)
    _tcp_connection =
      match \exhaustive\ sslctx
      | let ctx: SSLContext val =>
        TCPConnection.ssl_server(auth, ctx, fd, this, this)
      | None => TCPConnection.server(auth, fd, this, this)
      end

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    None

  fun ref _on_started() =>
    if not _tls then _tcp_connection.mute() end

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    // This sends close_notify. A muted connection would close hard here.
    _tcp_connection.close()
    _tcp_connection.mute()
    KeepReading

actor \nodoc\ _TestIdleClosingClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _how: _TestIdleClosingHow
  let _h: TestHelper
  var _timeouts: USize = 0
  var _throttled: Bool = false
  var _closed: Bool = false

  new create(
    port: String,
    how: _TestIdleClosingHow,
    sslctx: (SSLContext val | None),
    h: TestHelper)
  =>
    _how = how
    _h = h
    let auth = TCPConnectAuth(h.env.root)
    _tcp_connection =
      match \exhaustive\ sslctx
      | let ctx: SSLContext val =>
        TCPConnection.ssl_client(auth, ctx, "localhost", port, "", this, this)
      | None =>
        TCPConnection.client(auth, "localhost", port, "", this, this)
      end

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("couldn't connect")
    _h.complete(false)

  fun ref _on_connected() =>
    match _how
    | _TestIdleClosingQueued | _TestIdleClosingCloseNotify =>
      _tcp_connection.send(recover val Array[U8].init(1, 16_777_216) end)
    end

    if _how isnt _TestIdleClosingSetLater then _set_idle_timeout() end
    if _how isnt _TestIdleClosingCloseNotify then _tcp_connection.close() end
    if _how is _TestIdleClosingSetLater then _set_idle_timeout() end

  fun ref _set_idle_timeout() =>
    match MakeIdleTimeout(300)
    | let t: IdleTimeout => _tcp_connection.idle_timeout(t)
    end

  fun ref _on_throttled() =>
    _throttled = true

  fun ref _on_idle_timeout() =>
    _timeouts = _timeouts + 1
    match _how
    | _TestIdleClosingDisabled =>
      _tcp_connection.idle_timeout(None)
      _still_open()
    | _TestIdleClosingExtended if _timeouts == 1 => _set_idle_timeout()
    else
      _tcp_connection.close()
    end

  be _still_open() =>
    // The connection would have closed right after the callback.
    _h.assert_false(_closed, "closed with the timeout disabled")
    _h.complete(true)

  fun ref _on_closed() =>
    _closed = true
    match _how
    | _TestIdleClosingDisabled => None
    | _TestIdleClosingCloseNotify =>
      // A timeout can come before the connection is closing.
      _h.assert_true(_timeouts > 0, "no timeout")
      _h.assert_true(_throttled, "nothing was queued")
      _h.complete(true)
    else
      _h.assert_eq[USize](
        if _how is _TestIdleClosingExtended then 2 else 1 end, _timeouts)
      if _how is _TestIdleClosingQueued then
        _h.assert_true(_throttled, "nothing was queued")
      end
      _h.complete(true)
    end

class \nodoc\ iso _TestIdleTimerResetWhileClosing is UnitTest
  """
  A peer that still reads or sends keeps a closing connection open: both reset
  the idle timer.
  """
  fun name(): String => "net/mock/IdleTimerResetWhileClosing"

  fun apply(h: TestHelper) =>
    h.dispose_when_done(_TestIdleTimerResetWhileClosingActor(h))
    h.long_test(5_000_000_000)

class \nodoc\ _FAClosingEvents is AsioBackend
  """
  Counts `set_timer`, and reports that the socket is writeable once and
  readable once when the connection waits for it.
  """
  var set_timer_count: USize = 0
  var _write_sent: Bool = false
  var _target: (_AsioEventInjectable tag | None) = None
  var _fd: U32 = 0
  var _disposed: Bool = false

  new create(auth: AsioBackendAuth) => None

  fun ref set_target(target: _AsioEventInjectable tag) => _target = target

  fun ref create_event(fd: U32): AsioEventID =>
    _fd = fd
    _SyntheticEvent()

  fun ref destroy(event: AsioEventID) => None

  fun ref unsubscribe(event: AsioEventID) =>
    _disposed = true
    _inject(event, AsioEvent.dispose())

  fun ref resubscribe_read(event: AsioEventID) => None

  fun ref resubscribe_write(event: AsioEventID) =>
    if not (_write_sent = true) then
      _inject(event, AsioEvent.write())
      _inject(event, AsioEvent.read())
    end

  fun _inject(event: AsioEventID, flags: U32) =>
    match _target
    | let t: _AsioEventInjectable tag => t._inject_asio_event(event, flags)
    end

  fun ref create_timer_event(nsec: U64): AsioEventID => _SyntheticEvent()

  fun ref set_timer(event: AsioEventID, nsec: U64) =>
    set_timer_count = set_timer_count + 1

  fun ref set_readable(event: AsioEventID) => None
  fun ref set_unreadable(event: AsioEventID) => None
  fun ref set_writeable(event: AsioEventID) => None
  fun ref set_unwriteable(event: AsioEventID) => None
  fun ref event_fd(event: AsioEventID): U32 => _fd
  fun ref get_disposable(event: AsioEventID): Bool => _disposed

actor \nodoc\ _TestIdleTimerResetWhileClosingActor
  is (TCPConnectionActor[_FBBackpressureRetry, _FAClosingEvents]
    & ServerLifecycleEventReceiver[_FBBackpressureRetry, _FAClosingEvents]
    & _AsioEventInjectable)
  var _tcp_connection: TCPConnection[_FBBackpressureRetry, _FAClosingEvents] =
    TCPConnection[_FBBackpressureRetry, _FAClosingEvents].none()
  let _h: TestHelper
  var _closing: Bool = false

  new create(h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection[_FBBackpressureRetry, _FAClosingEvents].server(
        TCPServerAuth(_h.env.root),
        _SyntheticFd(),
        this,
        this)
    _tcp_connection._asio_ops().set_target(this)

  fun ref _connection()
    : TCPConnection[_FBBackpressureRetry, _FAClosingEvents]
  =>
    _tcp_connection

  be _inject_asio_event(event: AsioEventID, flags: U32) =>
    let before = _tcp_connection._asio_ops().set_timer_count
    _tcp_connection._event_notify(event, flags)
    let resets = _tcp_connection._asio_ops().set_timer_count - before
    if AsioEvent.writeable(flags) then
      _h.assert_true(_closing)
      _h.assert_true(resets > 0, "sending didn't reset the timer")
    elseif AsioEvent.readable(flags) then
      _h.assert_true(resets > 0, "receiving didn't reset the timer")
      _h.complete(true)
    end

  fun ref _on_start_failure(reason: StartFailureReason) => None

  fun ref _on_started() =>
    match MakeIdleTimeout(60_000)
    | let t: IdleTimeout => _tcp_connection.idle_timeout(t)
    end
    _tcp_connection.send("hello")

  fun ref _on_throttled() =>
    _tcp_connection.close()
    _closing = true

  be dispose() =>
    _tcp_connection.hard_close()

class \nodoc\ iso _TestIdleTimeoutSlowPeer is UnitTest
  """
  While the connection closes, a peer that made room for a byte since the last
  timeout keeps it open, although there was no event for that. A timeout from
  before `close()` has no effect. When there's no more room, the connection
  closes.
  """
  fun name(): String => "net/mock/IdleTimeoutSlowPeer"

  fun apply(h: TestHelper) =>
    h.dispose_when_done(_TestIdleTimeoutSlowPeerActor(h))
    h.long_test(5_000_000_000)

class \nodoc\ _FAKeepsTimers is AsioBackend
  let timers: Array[AsioEventID] = Array[AsioEventID]
  var _target: (_AsioEventInjectable tag | None) = None
  var _main_event: AsioEventID = AsioEvent.none()
  var _fd: U32 = 0
  var _disposed: Bool = false

  new create(auth: AsioBackendAuth) => None

  fun ref set_target(target: _AsioEventInjectable tag) => _target = target

  fun ref create_event(fd: U32): AsioEventID =>
    _fd = fd
    _main_event = _SyntheticEvent()
    _main_event

  fun ref destroy(event: AsioEventID) => None

  fun ref unsubscribe(event: AsioEventID) =>
    if event is _main_event then _disposed = true end
    match _target
    | let t: _AsioEventInjectable tag =>
      t._inject_asio_event(event, AsioEvent.dispose())
    end

  fun ref create_timer_event(nsec: U64): AsioEventID =>
    let event = _SyntheticEvent()
    timers.push(event)
    event

  fun ref resubscribe_read(event: AsioEventID) => None
  fun ref resubscribe_write(event: AsioEventID) => None
  fun ref set_timer(event: AsioEventID, nsec: U64) => None
  fun ref set_readable(event: AsioEventID) => None
  fun ref set_unreadable(event: AsioEventID) => None
  fun ref set_writeable(event: AsioEventID) => None
  fun ref set_unwriteable(event: AsioEventID) => None
  fun ref event_fd(event: AsioEventID): U32 => _fd
  fun ref get_disposable(event: AsioEventID): Bool => _disposed

class \nodoc\ _FBHasRoom is TCPBackend
  """
  Takes `room` bytes, and then no more until `room` changes. If `reset` is
  true, the peer has answered and then reset the connection.
  """
  var room: USize = 0
  var reset: Bool = false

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
  fun ref writev_max(): I32 => 1024

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    if reset then
      reset = false
      let answer = "sorry"
      buffer.copy_from(answer.array(), 0, offset, answer.size())
      (SocketResultOk, answer.size(), consume buffer)
    else
      (SocketResultRetry, 0, consume buffer)
    end

  fun ref sendv(event: AsioEventID,
    data: Array[ByteSeq] box,
    from: USize,
    count: USize,
    first_buffer_byte_offset: USize = 0)
    : (SocketResult, USize) ?
  =>
    if reset then
      (SocketResultError, 0)
    elseif room == 0 then
      (SocketResultRetry, 0)
    else
      (SocketResultOk, (room = 0).min(data(from)?.size()))
    end

actor \nodoc\ _TestIdleTimeoutSlowPeerActor
  is (TCPConnectionActor[_FBHasRoom, _FAKeepsTimers]
    & ServerLifecycleEventReceiver[_FBHasRoom, _FAKeepsTimers]
    & _AsioEventInjectable)
  var _tcp_connection: TCPConnection[_FBHasRoom, _FAKeepsTimers] =
    TCPConnection[_FBHasRoom, _FAKeepsTimers].none()
  let _h: TestHelper
  var _timeouts: USize = 0
  var _closed: Bool = false

  new create(h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection[_FBHasRoom, _FAKeepsTimers].server(
        TCPServerAuth(_h.env.root),
        _SyntheticFd(),
        this,
        this)
    _tcp_connection._asio_ops().set_target(this)

  fun ref _connection(): TCPConnection[_FBHasRoom, _FAKeepsTimers] =>
    _tcp_connection

  be _inject_asio_event(event: AsioEventID, flags: U32) =>
    _tcp_connection._event_notify(event, flags)

  fun ref _on_start_failure(reason: StartFailureReason) => None

  fun ref _on_started() =>
    match MakeIdleTimeout(60_000)
    | let t: IdleTimeout => _tcp_connection.idle_timeout(t)
    end
    _tcp_connection.send("hello")
    _tcp_connection.close()
    _fire_timers()

  be _fire_timers() =>
    try
      let timers = _tcp_connection._asio_ops().timers
      _h.assert_eq[USize](2, timers.size())

      _tcp_connection._event_notify(timers(0)?, AsioEvent.timer())
      _h.assert_false(_closed, "closed by the timer from before close()")

      _tcp_connection._tcp_ops().room = 1
      _tcp_connection._event_notify(timers(1)?, AsioEvent.timer())
      _h.assert_false(_closed, "closed although the peer made room")
      _h.assert_eq[USize](0, _timeouts)

      _tcp_connection._event_notify(timers(1)?, AsioEvent.timer())
      _h.assert_true(_closed, "not closed")
      _h.assert_eq[USize](1, _timeouts)
    else
      _h.fail("no timer")
    end
    _h.complete(true)

  fun ref _on_idle_timeout() =>
    _timeouts = _timeouts + 1

  fun ref _on_closed() =>
    _closed = true

  be dispose() =>
    _tcp_connection.hard_close()

class \nodoc\ iso _TestIdleTimeoutAfterReset is UnitTest
  """
  While the connection closes, the peer answers and then resets it. The idle
  timeout is the first thing that shows that, because it tries to send again.
  The application gets the answer, and no idle timeout.
  """
  fun name(): String => "net/mock/IdleTimeoutAfterReset"

  fun apply(h: TestHelper) =>
    h.dispose_when_done(_TestIdleTimeoutAfterResetActor(h))
    h.long_test(5_000_000_000)

actor \nodoc\ _TestIdleTimeoutAfterResetActor
  is (TCPConnectionActor[_FBHasRoom, _FAKeepsTimers]
    & ServerLifecycleEventReceiver[_FBHasRoom, _FAKeepsTimers]
    & _AsioEventInjectable)
  var _tcp_connection: TCPConnection[_FBHasRoom, _FAKeepsTimers] =
    TCPConnection[_FBHasRoom, _FAKeepsTimers].none()
  let _h: TestHelper
  var _received: String = ""

  new create(h: TestHelper) =>
    _h = h
    _tcp_connection =
      TCPConnection[_FBHasRoom, _FAKeepsTimers].server(
        TCPServerAuth(_h.env.root),
        _SyntheticFd(),
        this,
        this)
    _tcp_connection._asio_ops().set_target(this)

  fun ref _connection(): TCPConnection[_FBHasRoom, _FAKeepsTimers] =>
    _tcp_connection

  be _inject_asio_event(event: AsioEventID, flags: U32) =>
    _tcp_connection._event_notify(event, flags)

  fun ref _on_start_failure(reason: StartFailureReason) => None

  fun ref _on_started() =>
    match MakeIdleTimeout(60_000)
    | let t: IdleTimeout => _tcp_connection.idle_timeout(t)
    end
    _tcp_connection.send("hello")
    _tcp_connection.close()
    _fire_timer()

  be _fire_timer() =>
    try
      _tcp_connection._tcp_ops().reset = true
      let timers = _tcp_connection._asio_ops().timers
      _tcp_connection._event_notify(timers(1)?, AsioEvent.timer())
    else
      _h.fail("no timer")
      _h.complete(false)
    end

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _received = _received + String.from_iso_array(consume data)
    KeepReading

  fun ref _on_idle_timeout() =>
    _h.fail("idle timeout")

  fun ref _on_closed() =>
    _h.assert_eq[String]("sorry", _received)
    _h.complete(true)

  be dispose() =>
    _tcp_connection.hard_close()
