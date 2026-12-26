use "net"
use uri = "uri"
use "pony_test"
use "time"

class \nodoc\ iso _TestRedirectKeepsTimer is UnitTest
  """
  A timer goes on when a redirect needs a new connection. It fires with the
  token that the application has, at the same time as without the redirect. The
  token still cancels it, also while the new connection is being made.
  """
  let _mode: String

  new iso create(mode: String) =>
    _mode = mode

  fun name(): String => "redirect_follower/timer/" + _mode

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    h.dispose_when_done(_TimerListener(h, _mode))

actor \nodoc\ _TimerListener is TCPListenerActor
  """
  The first connection gets a redirect to the same server that is the last
  response on it. The second one gets a response, unless the timer should fire.
  """
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _mode: String
  let _servers: Array[_DelayedServer] = Array[_DelayedServer]
  var _client: (_TimerClient | None) = None

  new create(h: TestHelper, mode: String) =>
    _h = h
    _mode = mode
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), _EarlyResponseKit.host(), "0", this)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): _DelayedServer =>
    let fires = _mode == "fires"
    let server =
      if _servers.size() == 0 then
        let redirect =
          _EarlyResponseKit.response(
            "302 Found", "", "Location: /target\r\nConnection: close\r\n")
        _DelayedServer(_h, fd, redirect, if fires then 1_000 else 0 end)
      else
        let response = _EarlyResponseKit.response("200 OK", "target")
        _DelayedServer(_h, fd, if fires then "" else response end, 0)
      end
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    _client = _TimerClient(_h, consume port, _mode)

  fun ref _on_listen_failure() =>
    _h.fail("listener failed to start")
    _h.complete(false)

  be dispose() =>
    match _client
    | let c: _TimerClient => c.dispose()
    end
    for server in _servers.values() do server.dispose() end
    _tcp_listener.close()

actor \nodoc\ _DelayedServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  """
  Answers the first request after a delay, or never does if the answer is empty.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _answer: String
  let _delay: U64

  new create(h: TestHelper, fd: U32, answer: String, delay_millis: U64) =>
    _h = h
    _answer = answer
    _delay = delay_millis
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server failed to start")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    if _delay == 0 then
      _tcp_connection.send(_answer)
    else
      match MakeTimerDuration(_delay)
      | let duration: TimerDuration => _tcp_connection.set_timer(duration)
      end
    end
    KeepReading

  fun ref _on_timer(token: TimerToken) =>
    _tcp_connection.send(_answer)

actor \nodoc\ _TimerClient
  is (HTTPClientConnectionActor & RedirectFollowerNotify)
  var _http: RedirectFollower = RedirectFollower.none()
  let _h: TestHelper
  let _mode: String
  var _token: (TimerToken | None) = None
  var _start: U64 = 0

  new create(h: TestHelper, port: String, mode: String) =>
    _h = h
    _mode = mode
    let auth = TCPConnectAuth(h.env.root)
    let factory =
      {ref(target: uri.URI val)(auth, client = this): HTTPClientConnection =>
        client.redirected()
        if client.gives_up() then return HTTPClientConnection.none() end
        let o = Origin.from_uri(target)
        HTTPClientConnection(
          auth, o.host, o.port, client, ClientConnectionConfig)
      }
    _http =
      RedirectFollower(
        HTTPClientConnection(
          auth,
          _EarlyResponseKit.host(),
          port,
          this,
          ClientConnectionConfig),
        this,
        factory,
        5,
        Origin(false, _EarlyResponseKit.host(), port))

  fun ref _http_client_connection(): HTTPClientConnection =>
    _http.connection()

  fun ref _set_timer(millis: U64) =>
    match MakeTimerDuration(millis)
    | let duration: TimerDuration =>
      match \exhaustive\ _http.connection().set_timer(duration)
      | let token: TimerToken => _token = token
      | let _: SetTimerError => _h.fail("can't set the timer")
      end
    end

  fun ref _cancel_timer() =>
    match _token
    | let token: TimerToken => _http.connection().cancel_timer(token)
    end

  fun ref on_connected() =>
    // The second timer has another token than the one on the new connection.
    _set_timer(60_000)
    _cancel_timer()
    _start = Time.nanos()
    _set_timer(if _mode == "fires" then 1_500 else 60_000 end)
    _http.send_request(Request.get("/").build())

  fun ref redirected() =>
    match _mode
    | "cancel_in_factory" => _cancel_timer()
    | "give_up" =>
      _http.connection().close()
      _h.complete(true)
    end

  fun gives_up(): Bool => _mode == "give_up"

  fun ref on_response_complete() =>
    _h.assert_ne[String]("fires", _mode, "no response expected")
    if _mode == "cancel" then _cancel_timer() end
    // This fails if the first timer is still there.
    _set_timer(1)

  fun ref on_timer(token: TimerToken) =>
    match \exhaustive\ _token
    | let t: TimerToken => _h.assert_true(token == t, "another token")
    | None => _h.fail("no timer expected")
    end

    if _mode == "fires" then
      // With the whole time again after the redirect, it would be 2500.
      let elapsed = (Time.nanos() - _start) / 1_000_000
      _h.assert_true(
        (elapsed >= 1_450) and (elapsed < 2_500),
        "after " + elapsed.string() + " ms")
    end
    _h.complete(true)

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("connection failed")
    _h.complete(false)

  fun ref on_closed() =>
    _h.fail("closed")
    _h.complete(false)

class \nodoc\ iso _TestTimerOfTCPConnection is UnitTest
  """
  `on_timer()` also gets a timer that the actor sets on its TCP connection.
  """
  fun name(): String => "http_client_connection/timer_of_tcp_connection"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      _ClosingListener(h, {(port) => h.dispose_when_done(_TCPTimer(h, port)) }))

actor \nodoc\ _TCPTimer is HTTPClientConnectionActor
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  var _token: (TimerToken | None) = None

  new create(h: TestHelper, port: String) =>
    _h = h
    _http =
      HTTPClientConnection(
        TCPConnectAuth(h.env.root),
        _EarlyResponseKit.host(),
        port,
        this,
        ClientConnectionConfig)

  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_connected() =>
    match MakeTimerDuration(1)
    | let duration: TimerDuration =>
      match _connection().set_timer(duration)
      | let token: TimerToken => _token = token
      end
    end

  fun ref on_timer(token: TimerToken) =>
    match \exhaustive\ _token
    | let t: TimerToken => _h.assert_true(token == t)
    | None => _h.fail("no timer expected")
    end
    _h.complete(true)

class \nodoc\ iso _TestRedirectFactoryClosesAndGivesUp is UnitTest
  """
  The function that makes the new connection can close the old one and return
  `none()`. If the socket stayed subscribed, this program would never end.
  """
  fun name(): String => "redirect_follower/factory_closes_and_gives_up"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_TimerListener(h, "give_up"))
