use "net"
use uri = "uri"
use "pony_test"

actor \nodoc\ _UnrequestedListener is TCPListenerActor
  """
  Connects a client that sends `requests` requests, one after the other, and
  expects `expected`: the bodies of the responses that it gets. The server sends
  `greeting` when it accepts the connection, and one of `answers` for each read.
  The client gets `idle` before it sends anything. Each request has `header`, if
  it isn't empty. The test ends when both sides have closed.
  """
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _greeting: String
  let _answers: Array[String] val
  let _requests: USize
  let _expected: Array[String] val
  let _idle: String
  let _header: String
  let _servers: Array[_UnrequestedServer] = Array[_UnrequestedServer]
  var _client: (_UnrequestedClient | None) = None

  new create(
    h: TestHelper,
    greeting: String,
    answers: Array[String] val,
    requests: USize,
    expected: Array[String] val,
    idle: String = "",
    header: String = "")
  =>
    _h = h
    _greeting = greeting
    _answers = answers
    _requests = requests
    _expected = expected
    _idle = idle
    _header = header
    h.expect_action("client closed")
    h.expect_action("server closed")
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), _EarlyResponseKit.host(), "0", this)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): _UnrequestedServer =>
    let server = _UnrequestedServer(_h, fd, _greeting, _answers)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    _client =
      _UnrequestedClient(
        _h, consume port, _requests, _expected, _idle, _header)

  fun ref _on_listen_failure() =>
    _h.fail("listener failed to start")
    _h.complete(false)

  be dispose() =>
    match _client
    | let c: _UnrequestedClient => c.dispose()
    end
    for server in _servers.values() do server.dispose() end
    _tcp_listener.close()

actor \nodoc\ _UnrequestedServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _greeting: String
  let _answers: Array[String] val
  var _next: USize = 0

  new create(
    h: TestHelper,
    fd: U32,
    greeting: String,
    answers: Array[String] val)
  =>
    _h = h
    _greeting = greeting
    _answers = answers
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_started() =>
    if _greeting != "" then _tcp_connection.send(_greeting) end

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server failed to start")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    try
      _tcp_connection.send(_answers(_next = _next + 1)?)
    end
    KeepReading

  fun ref _on_closed() =>
    _h.complete_action("server closed")

actor \nodoc\ _UnrequestedClient is HTTPClientConnectionActor
  """
  Sends the next request from `on_response_complete()`. After as many responses
  as it expects, `send_request()` has to return `ConnectionClosed` there.
  Finishes the test when the connection closes, which has to be after the
  callback. Closes it itself after the last request.
  """
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  let _requests: USize
  let _expected: Array[String] val
  let _idle: String
  let _header: String
  let _bodies: Array[String] = Array[String]
  var _body: String ref = String
  var _sent: USize = 0
  var _completing: Bool = false

  new create(
    h: TestHelper,
    port: String,
    requests: USize,
    expected: Array[String] val,
    idle: String,
    header: String)
  =>
    _h = h
    _requests = requests
    _expected = expected
    _idle = idle
    _header = header
    _http =
      HTTPClientConnection(
        TCPConnectAuth(h.env.root),
        _EarlyResponseKit.host(),
        port,
        this,
        ClientConnectionConfig)

  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_connected() =>
    _http._on_received(_idle.clone().iso_array())
    _send()

  fun ref _send() =>
    if _sent < _requests then
      let expected =
        if _bodies.size() < _expected.size() then
          SendRequestOK
        else
          ConnectionClosed
        end
      _sent = _sent + 1
      let request = Request.get("/")
      if _header != "" then request.header("Connection", _header) end
      _h.assert_is[SendRequestResult](
        expected, _http.send_request(request.build()))
    end

  fun ref on_response(response: Response val) =>
    _body = String

  fun ref on_body_chunk(data: Array[U8] val) =>
    _body.append(data)

  fun ref on_response_complete() =>
    _bodies.push(_body.clone())
    if _sent == _requests then
      _http.close()
    else
      _completing = true
      _send()
      _completing = false
    end

  fun ref on_parse_error(err: ParseError) =>
    _h.fail("parse error")

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("connection failed")
    _h.complete(false)

  fun ref on_closed() =>
    _h.assert_false(_completing, "closed during on_response_complete()")
    _h.assert_array_eq[String](_expected, _bodies)
    _h.complete_action("client closed")

class \nodoc\ iso _TestUnrequestedWithResponse is UnitTest
  """
  Data that arrives together with a response, before the next request is sent,
  isn't the response to that request.
  """
  fun name(): String => "unrequested/with_response"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    let two: String val =
      _EarlyResponseKit.response("200 OK", "ok") +
        _EarlyResponseKit.response("200 OK", "wrong")
    h.dispose_when_done(
      _UnrequestedListener(h, "", [two; "HTTP/1.1 2"], 2, ["ok"]))

class \nodoc\ iso _TestUnrequestedWhileIdle is UnitTest
  """
  Data that arrives while no request is pending closes the connection.
  """
  fun name(): String => "unrequested/while_idle"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      _UnrequestedListener(
        h,
        _EarlyResponseKit.response("408 Request Timeout", "timeout"),
        [],
        0,
        []))

class \nodoc\ iso _TestUnrequestedEmptyLines is UnitTest
  """
  Empty lines are ignored before the first request and after a response.
  """
  fun name(): String => "unrequested/empty_lines"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      _UnrequestedListener(
        h,
        "",
        [ _EarlyResponseKit.response("200 OK", "one") + "\r\n"
          _EarlyResponseKit.response("200 OK", "two") + "\r\n\n"
          _EarlyResponseKit.response("200 OK", "three") ],
        3,
        ["one"; "two"; "three"]
        where idle = "\r\n\n"))

class \nodoc\ iso _TestPersistence is UnitTest
  """
  Which responses leave the connection open for another request.
  """
  fun name(): String => "last_response/persistence"

  fun apply(h: TestHelper) =>
    for (request, version, response, persists) in
      [ as (String, Version, Array[String], Bool):
        ("", HTTP11, [], true)
        ("", HTTP11, ["keep-alive"], true)
        ("", HTTP11, ["close"], false)
        ("", HTTP11, ["Close"], false)
        ("", HTTP11, ["upgrade, \tCLOSE ,x"], false)
        ("", HTTP11, ["x"; "close"], false)
        ("", HTTP11, ["closed"; "not close"; ""; ","], true)
        ("", HTTP10, [], false)
        ("", HTTP10, ["Keep-Alive"], true)
        ("", HTTP10, ["keep-alive, close"], false)
        ("", HTTP10, ["close"; "keep-alive"], false)
        ("", HTTP10, ["x"], false)
        ("close", HTTP11, [], false)
        ("close", HTTP11, ["keep-alive"], false)
        ("close", HTTP10, ["keep-alive"], false)
        ("keep-alive", HTTP11, [], true)
        ("keep-alive", HTTP10, [], false) ].values()
    do
      let request_headers = Headers .> add("Connection", request)
      let headers = Headers .> add("X-Connection", "close")
      for value in response.values() do headers.add("Connection", value) end
      h.assert_eq[Bool](
        persists,
        _Persistence(request_headers, version, headers),
        request + " / " + ",".join(response.values()))
    end

class \nodoc\ iso _TestLastResponse is UnitTest
  """
  After a response that says that it's the last one, the client closes the
  connection, although the server doesn't.
  """
  let _start: String

  new iso create(start: String) =>
    _start = start

  fun name(): String =>
    "last_response/closes/" + _start.clone() .> replace("\r\n", " ")

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      _UnrequestedListener(
        h, "", [_start + "Content-Length: 2\r\n\r\nok"], 2, ["ok"]))

class \nodoc\ iso _TestCloseInRequest is UnitTest
  """
  A request with `Connection: close` is the last one on its connection, whatever
  the response says.
  """
  fun name(): String => "last_response/close_in_request"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      _UnrequestedListener(
        h,
        "",
        [_EarlyResponseKit.response("200 OK", "ok")],
        2,
        ["ok"]
        where header = "close"))

class \nodoc\ iso _TestEarlyLastResponse is UnitTest
  """
  If the server ends the connection with a response before it has read all of an
  upload, the client doesn't send the rest.
  """
  fun name(): String => "last_response/early"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    h.expect_action("client closed")
    h.expect_action("server closed")
    let closed = _ClosedConnections(h)
    let response =
      _EarlyResponseKit.response(
        "413 Content Too Large", "nope", "Connection: close\r\n")
    h.dispose_when_done(
      _EarlyListener(
        h,
        response,
        {(port, listener) =>
          h.dispose_when_done(_EarlyLastClient(h, port, listener))
        },
        {(sent, received) => closed.server_closed(sent, received) }))

actor \nodoc\ _EarlyLastClient is _EarlyClient
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  let _listener: _EarlyListener

  new create(h': TestHelper, port: String, listener: _EarlyListener) =>
    _h = h'
    _listener = listener
    _http = connect(port)

  fun h(): TestHelper => _h
  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_response_complete() =>
    assert_throttled()
    let next = _http.send_request(Request.get("/next").build())
    _h.assert_true(next is ConnectionClosed)
    // The server only sees that the client has closed when it reads again.
    _listener.resume()

  fun ref on_closed() =>
    _h.complete_action("client closed")

class \nodoc\ iso _TestReconnectAfterLastResponse is UnitTest
  """
  A client that connects again in `on_closed()` after a last response gets each
  response from its new connection.
  """
  fun name(): String => "last_response/reconnect"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    h.dispose_when_done(_ReconnectListener(h))

actor \nodoc\ _ReconnectListener is TCPListenerActor
  """
  The response on each connection has the number of the connection.
  """
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _servers: Array[_LastRedirectServer] = Array[_LastRedirectServer]
  var _client: (_ReconnectClient | None) = None

  new create(h: TestHelper) =>
    _h = h
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), _EarlyResponseKit.host(), "0", this)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): _LastRedirectServer =>
    let response =
      _EarlyResponseKit.response(
        "200 OK",
        (_servers.size() + 1).string(),
        "Connection: close\r\n")
    let server = _LastRedirectServer(_h, fd, response)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    _client = _ReconnectClient(_h, consume port)

  fun ref _on_listen_failure() =>
    _h.fail("listener failed to start")
    _h.complete(false)

  be dispose() =>
    match _client
    | let c: _ReconnectClient => c.dispose()
    end
    for server in _servers.values() do server.dispose() end
    _tcp_listener.close()

actor \nodoc\ _ReconnectClient is HTTPClientConnectionActor
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  let _port: String
  var _round: USize = 0
  var _done: Bool = false

  new create(h: TestHelper, port: String) =>
    _h = h
    _port = port
    _connect()

  fun ref _connect() =>
    _round = _round + 1
    _http =
      HTTPClientConnection(
        TCPConnectAuth(_h.env.root),
        _EarlyResponseKit.host(),
        _port,
        this,
        ClientConnectionConfig)

  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_connected() =>
    _http.send_request(Request.get("/").build())

  fun ref on_body_chunk(data: Array[U8] val) =>
    _h.assert_eq[String](_round.string(), String.from_array(data))

  fun ref on_response_complete() =>
    _done = _round == 20

  fun ref on_closed() =>
    if _done then _h.complete(true) else _connect() end

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("connection failed")
    _h.complete(false)

class \nodoc\ iso _TestKeepAliveOfHTTP10 is UnitTest
  """
  A server that uses HTTP/1.0 can keep the connection open too.
  """
  fun name(): String => "last_response/http_1_0_keep_alive"

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    let start = "HTTP/1.0 200 OK\r\nConnection: keep-alive\r\n"
    h.dispose_when_done(
      _UnrequestedListener(
        h,
        "",
        [ start + "Content-Length: 3\r\n\r\none"
          start + "Content-Length: 3\r\n\r\ntwo" ],
        2,
        ["one"; "two"]))

class \nodoc\ iso _TestLastResponseIsRedirect is UnitTest
  """
  If a redirect to the same server is the last response on its connection, the
  follower uses a new connection.
  """
  let _name: String
  let _redirect: String

  new iso create(name': String, redirect: String) =>
    _name = name'
    _redirect = redirect

  fun name(): String => "last_response/redirect/" + _name

  fun apply(h: TestHelper) =>
    h.long_test(5_000_000_000)
    h.dispose_when_done(_LastRedirectListener(h, _redirect))

actor \nodoc\ _LastRedirectListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _redirect: String
  let _servers: Array[_LastRedirectServer] = Array[_LastRedirectServer]
  var _client: (_LastRedirectClient | None) = None

  new create(h: TestHelper, redirect: String) =>
    _h = h
    _redirect = redirect
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), _EarlyResponseKit.host(), "0", this)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): _LastRedirectServer =>
    // Only the first connection gets the redirect.
    let answer =
      if _servers.size() == 0 then
        _redirect
      else
        _EarlyResponseKit.response("200 OK", "target")
      end
    let server = _LastRedirectServer(_h, fd, answer)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    _client = _LastRedirectClient(_h, consume port)

  fun ref _on_listen_failure() =>
    _h.fail("listener failed to start")
    _h.complete(false)

  be dispose() =>
    match _client
    | let c: _LastRedirectClient => c.dispose()
    end
    for server in _servers.values() do server.dispose() end
    _tcp_listener.close()

actor \nodoc\ _LastRedirectServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  """
  Answers the first request. A response that has no length ends when the server
  closes.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _answer: String
  var _answered: Bool = false

  new create(h: TestHelper, fd: U32, answer: String) =>
    _h = h
    _answer = answer
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server failed to start")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    if not (_answered = true) then
      _tcp_connection.send(_answer)
      if not _answer.contains("Content-Length") then _tcp_connection.close() end
    end
    KeepReading

actor \nodoc\ _LastRedirectClient
  is (HTTPClientConnectionActor & RedirectFollowerNotify)
  var _http: RedirectFollower = RedirectFollower.none()
  let _h: TestHelper
  var _body: String ref = String

  new create(h: TestHelper, port: String) =>
    _h = h
    let auth = TCPConnectAuth(h.env.root)
    let factory =
      {ref(target: uri.URI val)(auth, client = this): HTTPClientConnection =>
        let o = Origin.from_uri(target)
        HTTPClientConnection(
          auth, o.host, o.port, client, ClientConnectionConfig)
      }
    _http =
      RedirectFollower(
        HTTPClientConnection(
          auth, _EarlyResponseKit.host(), port, this, ClientConnectionConfig),
        this,
        factory,
        5,
        Origin(false, _EarlyResponseKit.host(), port))

  fun ref _http_client_connection(): HTTPClientConnection =>
    _http.connection()

  fun ref on_connected() =>
    _http.send_request(Request.get("/").build())

  fun ref on_body_chunk(data: Array[U8] val) =>
    _body.append(data)

  fun ref on_response_complete() =>
    _h.assert_eq[String]("target", _body.clone())
    _h.complete(true)

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("connection failed")
    _h.complete(false)

  fun ref on_closed() =>
    _h.fail("closed before the redirect was followed")
    _h.complete(false)
