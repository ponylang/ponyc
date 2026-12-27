use "constrained_types"
use "pony_test"
use "time"

class \nodoc\ iso _TestReplacedConnectionEvents is UnitTest
  """
  An actor can replace its connection while the old one still waits for its peer
  to close. Then the new connection gets the events and messages of the old one.
  It cleans up the old socket and the old timer, and uses its own socket.
  """
  let _when: String

  new iso create(when: String) =>
    _when = when

  fun name(): String => "net/ReplacedConnection/events_" + _when

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    let when = _when
    h.dispose_when_done(
      _TestSlowClosingListener(
        h, {(port) => h.dispose_when_done(_TestStrayClient(h, port, when)) }))

actor \nodoc\ _TestStrayClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  """
  Gives its connection the events of a socket and a timer that aren't the
  connection's, and then sends a request.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper

  new create(h: TestHelper, port: String, when: String) =>
    _h = h
    _tcp_connection =
      TCPConnection.client(
        TCPConnectAuth(_h.env.root),
        "127.0.0.1",
        port,
        "",
        this,
        this where ip_version = IP4)

    if when == "before_connecting" then
      _deliver_stray_events()
    else
      // This comes right after the message that starts to connect.
      _deliver_later()
    end

  fun ref _connection(): TCPConnection => _tcp_connection

  be _deliver_later() => _deliver_stray_events()

  fun ref _deliver_stray_events() =>
    let fd = @socket(_AF.inet(), _SOCK.stream(), _SO.none())
    if fd < 0 then
      _h.fail("could not open a socket")
      _h.complete(false)
      return
    end

    _tcp_connection.read_again()

    let socket_event = _PonyAsio.create_event(fd.u32())
    _tcp_connection._event_notify(socket_event, AsioEvent.read_write())
    _h.assert_true(_PonyAsio.get_disposable(socket_event), "socket")

    let timer_event = _PonyAsio.create_timer_event(3_600_000_000_000)
    _tcp_connection._event_notify(timer_event, AsioEvent.timer())
    _h.assert_true(_PonyAsio.get_disposable(timer_event), "timer")

  fun ref _on_connected() =>
    _tcp_connection.send("request")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _h.assert_eq[String]("request", String.from_iso_array(consume data))
    _h.complete(true)
    KeepReading

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("client could not connect")
    _h.complete(false)

class \nodoc\ iso _TestReplacedByPlaceholder is UnitTest
  """
  A `none()` placeholder cleans up the socket and the timer of the connection
  that it replaced.
  """
  fun name(): String => "net/ReplacedConnection/by_placeholder"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    _TestPlaceholderConnection(h)

actor \nodoc\ _TestPlaceholderConnection is TCPConnectionActor
  var _tcp_connection: TCPConnection = TCPConnection.none()

  new create(h: TestHelper) =>
    let fd = @socket(_AF.inet(), _SOCK.stream(), _SO.none())
    if fd < 0 then
      h.fail("could not open a socket")
      h.complete(false)
      return
    end

    let socket_event = _PonyAsio.create_event(fd.u32())
    _tcp_connection._event_notify(socket_event, AsioEvent.read_write())
    h.assert_true(_PonyAsio.get_disposable(socket_event), "socket")

    let timer_event = _PonyAsio.create_timer_event(3_600_000_000_000)
    _tcp_connection._event_notify(timer_event, AsioEvent.timer())
    h.assert_true(_PonyAsio.get_disposable(timer_event), "timer")
    h.complete(true)

  fun ref _connection(): TCPConnection => _tcp_connection

class \nodoc\ iso _TestReplacedListener is UnitTest
  """
  An actor closes its listener and opens another one. If the new listener
  doesn't destroy the event of the old one, the test program never ends.
  """
  fun name(): String => "net/ReplacedListener"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TestReplacingListener(h))

actor \nodoc\ _TestReplacingListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  var _count: USize = 0

  new create(h: TestHelper) =>
    _h = h
    _listen()

  fun ref _listen() =>
    _count = _count + 1
    _tcp_listener =
      TCPListener(
        TCPListenAuth(_h.env.root),
        "127.0.0.1",
        "0",
        this where ip_version = IP4)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): TCPConnectionActor ? => error

  fun ref _on_listening() =>
    if _count == 1 then
      _tcp_listener.close()
      _listen()
    else
      _h.complete(true)
    end

  fun ref _on_listen_failure() =>
    _h.fail("could not listen")
    _h.complete(false)

class \nodoc\ iso _TestReplacedUDPSocketReadsAgain is UnitTest
  """
  A UDP socket that isn't bound yet ignores the message to read again that the
  socket before it sent to the actor.
  """
  fun name(): String => "net/ReplacedUDPSocket/read_again"

  fun apply(h: TestHelper) =>
    UDPSocket.none().read_again()
    ConnectedUDPSocket.none().read_again()

class \nodoc\ iso _TestReplaceClosingConnection is UnitTest
  """
  An actor closes its connection and opens another one, several times. The
  server closes its side a bit later, at different times. Each new connection
  gets the answer to its own request.
  """
  fun name(): String => "net/ReplacedConnection/closing"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    h.dispose_when_done(
      _TestSlowClosingListener(
        h,
        {(port) => h.dispose_when_done(_TestReplacingClient(h, port)) }))

actor \nodoc\ _TestReplacingClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _port: String
  var _round: USize = 0

  new create(h: TestHelper, port: String) =>
    _h = h
    _port = port
    _connect()

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _connect() =>
    _round = _round + 1
    _tcp_connection =
      TCPConnection.client(
        TCPConnectAuth(_h.env.root),
        "127.0.0.1",
        _port,
        "",
        this,
        this where ip_version = IP4)

  fun ref _on_connected() =>
    _tcp_connection.send(_round.string())

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _h.assert_eq[String](
      _round.string(), String.from_iso_array(consume data))

    if _round == 50 then
      _h.complete(true)
    else
      _tcp_connection.close()
      _connect()
    end
    KeepReading

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("client could not connect in round " + _round.string())
    _h.complete(false)

actor \nodoc\ _TestSlowClosingListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _start: {(String)} val
  let _servers: Array[_TestSlowClosingEcho] = Array[_TestSlowClosingEcho]

  new create(h: TestHelper, start: {(String)} val) =>
    _h = h
    _start = start
    _tcp_listener =
      TCPListener(
        TCPListenAuth(_h.env.root),
        "127.0.0.1",
        "0",
        this where ip_version = IP4)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): _TestSlowClosingEcho =>
    let server = _TestSlowClosingEcho(_h, fd, _servers.size().u64())
    _servers.push(server)
    server

  fun ref _on_closed() =>
    for server in _servers.values() do server.dispose() end

  fun ref _on_listening() =>
    _start(_tcp_listener.local_address().port().string())

  fun ref _on_listen_failure() =>
    _h.fail("Unable to open _TestSlowClosingListener")
    _h.complete(false)

actor \nodoc\ _TestSlowClosingEcho
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  """
  Sends back what it gets, and closes `delay` times 20 microseconds later.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _delay: U64
  let _timers: Timers = Timers

  new create(h: TestHelper, fd: U32, delay: U64) =>
    _h = h
    _delay = delay
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(_h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server could not start")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _tcp_connection.send(consume data)
    let close_it: {()} val = {()(self = recover tag this end) => self.close() }
    _timers(
      Timer(
        object iso is TimerNotify
          fun ref apply(timer: Timer, count: U64): Bool =>
            close_it()
            false
        end,
        _delay * 20_000))
    KeepReading

  be close() =>
    _tcp_connection.close()

  fun ref _on_closed() =>
    _timers.dispose()

class \nodoc\ iso _TestListenerForgetsReplacedConnection is UnitTest
  """
  A server actor replaces its connection before `_on_closed` arrives for it.
  Its listener has a limit of 1, and accepts the next client all the same.
  """
  let _how: _TestReplaceHow

  new iso create(how: _TestReplaceHow) =>
    _how = how

  fun name(): String =>
    "net/ReplacedConnection/listener_limit/" + _how.name()

  fun apply(h: TestHelper) =>
    // Below its limit, a listener takes 10 seconds to find a replaced
    // connection. This one is full, so each of the two takes about one.
    h.long_test(15_000_000_000)
    h.dispose_when_done(_TestLimitOfOneListener(h, _how))

primitive \nodoc\ _TestReplaceAtOnce
  fun name(): String => "at_once"

primitive \nodoc\ _TestReplaceLater
  fun name(): String => "in_a_later_message"

primitive \nodoc\ _TestReplaceWithoutClose
  fun name(): String => "without_close"

type _TestReplaceHow is
  (_TestReplaceAtOnce | _TestReplaceLater | _TestReplaceWithoutClose)

actor \nodoc\ _TestLimitOfOneListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _how: _TestReplaceHow
  var _clients: USize = 0

  new create(h: TestHelper, how: _TestReplaceHow) =>
    _h = h
    _how = how
    match \exhaustive\ MakeMaxSpawn(1)
    | let limit: MaxSpawn =>
      _tcp_listener =
        TCPListener(
          TCPListenAuth(_h.env.root),
          "127.0.0.1",
          "0",
          this where ip_version = IP4, limit = limit)
    | let _: ValidationFailure =>
      _h.fail("MakeMaxSpawn(1) failed")
      _h.complete(false)
    end

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): _TestReplacingServer =>
    _TestReplacingServer(_h, fd, _how)

  fun ref _on_listening() => next_client()

  fun ref _on_listen_failure() =>
    _h.fail("could not listen")
    _h.complete(false)

  be next_client() =>
    if _clients == 3 then
      _h.complete(true)
    else
      _clients = _clients + 1
      let port = _tcp_listener.local_address().port().string()
      _h.dispose_when_done(_TestOneAnswerClient(_h, consume port, this))
    end

actor \nodoc\ _TestReplacingServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  """
  Sends back what it gets, and then replaces its connection.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _how: _TestReplaceHow

  new create(h: TestHelper, fd: U32, how: _TestReplaceHow) =>
    _h = h
    _how = how
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(_h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server could not start")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _tcp_connection.send(consume data)
    match \exhaustive\ _how
    | _TestReplaceAtOnce =>
      _tcp_connection.close()
      _tcp_connection = TCPConnection.none()
    | _TestReplaceLater =>
      _tcp_connection.close()
      _replace()
    | _TestReplaceWithoutClose =>
      _tcp_connection = TCPConnection.none()
    end
    KeepReading

  be _replace() => _tcp_connection = TCPConnection.none()

actor \nodoc\ _TestOneAnswerClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  """
  Closes its connection when it gets an answer.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _listener: _TestLimitOfOneListener

  new create(h: TestHelper, port: String, listener: _TestLimitOfOneListener) =>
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

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_connected() => _tcp_connection.send("x")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _tcp_connection.close()
    KeepReading

  fun ref _on_closed() => _listener.next_client()

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("client could not connect")
    _h.complete(false)
