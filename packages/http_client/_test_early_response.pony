// pony-lint: off style/file-naming
// pony-lint: on style/file-naming
use "net"
use "pony_test"
use uri = "uri"

// The tests that need a full send buffer register on POSIX only, because
// Windows loopback never fills it.

primitive \nodoc\ _EarlyResponseKit
  fun body_size(): USize =>
    1024 * 1024

  fun host(): String =>
    ifdef linux then "127.0.0.2" else "localhost" end

  fun upload(): HTTPRequest val =>
    Request.post("/upload")
      .body(recover val Array[U8].init('x', body_size()) end)
      .build()

  fun response(status: String, body: String, header: String = ""): String =>
    "HTTP/1.1 " + status + "\r\n" + header + "Content-Length: " +
    body.size().string() + "\r\n\r\n" + body

actor \nodoc\ _EarlyListener is TCPListenerActor
  """
  Calls `client` with the port and this listener once it listens, and gives each
  connection an `_EarlyServer` that responds to uploads with `response`. When a
  connection closes, calls `on_close` with the size of the upload and how much
  of it the server has read.
  """
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _response: String
  let _client: {(String, _EarlyListener)} val
  let _on_close: {(USize, USize)} val
  let _servers: Array[_EarlyServer] = Array[_EarlyServer]

  new create(
    h: TestHelper,
    response: String,
    client: {(String, _EarlyListener)} val,
    on_close: {(USize, USize)} val = {(sent, received) => None })
  =>
    _h = h
    _response = response
    _client = client
    _on_close = on_close
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), _EarlyResponseKit.host(), "0", this)

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _EarlyServer =>
    let server = _EarlyServer(_h, fd, _response, _on_close)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    _client(_tcp_listener.local_address().port().string(), this)

  fun ref _on_listen_failure() =>
    _h.fail("listener failed to start")
    _h.complete(false)

  be resume() =>
    for server in _servers.values() do server.resume() end

  be read_some() =>
    for server in _servers.values() do server.read_some() end

  be say(response: String) =>
    for server in _servers.values() do server.say(response) end

  be hang_up() =>
    for server in _servers.values() do server.dispose() end

  be dispose() =>
    for server in _servers.values() do server.dispose() end
    _tcp_listener.close()

actor \nodoc\ _EarlyServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  """
  Responds to each upload as soon as it has read the headers and part of the
  body, and stops reading. After `resume()`, it reads the rest. After
  `read_some()`, it reads a bit more of the upload and stops again. Responds to
  every other request with `200` and the request line. What it reads after the
  end of an upload counts as the next request, so extra or missing bytes in
  between change that line.
  """
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _response: String
  let _on_close: {(USize, USize)} val
  var _head: String ref = String
  var _upload_size: USize = 0
  var _upload_read: USize = 0
  var _responded: Bool = false
  var _read_until: USize = USize.max_value()

  new create(
    h: TestHelper,
    fd: U32,
    response: String,
    on_close: {(USize, USize)} val)
  =>
    _h = h
    _response = response
    _on_close = on_close
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server connection failed to start")
    _h.complete(false)

  fun ref _on_started() =>
    // BSDs need a larger buffer, or the kernel's flow control stalls.
    _tcp_connection.set_so_rcvbuf(ifdef bsd then 16384 else 4096 end)

  be say(response: String) =>
    _tcp_connection.send(response)

  be read_some() =>
    _read_until = _upload_read + (128 * 1024)
    _tcp_connection.unmute()

  be resume() =>
    // With the small buffer, reading the rest takes many seconds.
    _tcp_connection.set_so_rcvbuf(256 * 1024)
    _tcp_connection.unmute()

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    var bytes: Array[U8] val = consume data

    if _upload_read < _upload_size then
      let part = bytes.size().min(_upload_size - _upload_read)
      _upload_read = _upload_read + part
      bytes = bytes.trim(part)
    end

    if bytes.size() > 0 then _read_head(bytes) end

    if (not _responded) and (_upload_read > 0) then
      _responded = true
      _tcp_connection.send(_response)
      _tcp_connection.mute()
    elseif _upload_read >= _read_until then
      _tcp_connection.mute()
    end
    KeepReading

  fun ref _read_head(bytes: Array[U8] val) =>
    _head.append(bytes)
    try
      let size = _head.find("\r\n\r\n")?.usize() + 4
      let line: String = _head.split_by("\r\n")(0)?
      if line.at("POST") then
        _upload_size = _EarlyResponseKit.body_size()
        _upload_read = _head.size() - size
        _responded = false
      else
        _tcp_connection.send(_EarlyResponseKit.response("200 OK", line))
      end
      _head.clear()
    end

  fun ref _on_closed() =>
    _on_close(_upload_size, _upload_read)

trait \nodoc\ _EarlyClient is HTTPClientConnectionActor
  """
  Sends an upload when it connects, with a small send buffer, and fails the test
  on callbacks that the test doesn't expect.
  """
  fun h(): TestHelper

  fun ref connect(port: String): HTTPClientConnection =>
    HTTPClientConnection(
      TCPConnectAuth(h().env.root),
      _EarlyResponseKit.host(),
      port,
      this,
      ClientConnectionConfig)

  fun ref on_connected() =>
    let http = _http_client_connection()
    http._connection().set_so_sndbuf(16384)
    http.send_request(_EarlyResponseKit.upload())

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    h().fail("connection failed")
    h().complete(false)

  fun ref on_parse_error(err: ParseError) =>
    h().fail("parse error")
    h().complete(false)

  fun ref assert_throttled() =>
    h().assert_true(
      _http_client_connection()._is_throttled(),
      "the send buffer must be full")

class \nodoc\ iso _TestEarlyResponseWhileServerStalls is UnitTest
  """
  The client gets a response that arrives before the server has read the
  request, although the server never reads the rest. While the request is being
  sent, `send_request()` returns `ResponsePending`.
  """
  fun name(): String => "early_response/while_server_stalls"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener) => h.dispose_when_done(_StallClient(h, port)) })
    h.dispose_when_done(listener)

actor \nodoc\ _StallClient is _EarlyClient
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  var _status: U16 = 0
  var _nested: (SendRequestResult | None) = None

  new create(h': TestHelper, port: String) =>
    _h = h'
    _http = connect(port)

  fun h(): TestHelper => _h
  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_throttled() =>
    if _nested is None then
      _nested = _http.send_request(Request.get("/nested").build())
    end

  fun ref on_response(response: Response val) =>
    _status = response.status

  fun ref on_response_complete() =>
    assert_throttled()
    _h.assert_eq[U16](422, _status)
    _h.assert_true(_nested is ResponsePending)
    _h.complete(true)

class \nodoc\ iso _TestCloseWhileThrottled is UnitTest
  """
  `close()` drops the unsent part of an upload and the request that waits for
  it, and calls `on_closed()` once.
  """
  fun name(): String => "early_response/close_while_throttled"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    h.expect_action("client closed")
    h.expect_action("server closed")
    let closed = _ClosedConnections(h)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener) =>
          h.dispose_when_done(_CloseClient(h, port, listener, false))
        },
        {(sent, received) => closed.server_closed(sent, received) })
    h.dispose_when_done(listener)

class \nodoc\ iso _TestCloseInOnUnthrottled is UnitTest
  """
  `close()` in `on_unthrottled()` drops the unsent part of an upload too.
  """
  fun name(): String => "early_response/close_in_on_unthrottled"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    h.expect_action("client closed")
    h.expect_action("server closed")
    let closed = _ClosedConnections(h)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener) =>
          h.dispose_when_done(_CloseClient(h, port, listener, true))
        },
        {(sent, received) => closed.server_closed(sent, received) })
    h.dispose_when_done(listener)

actor \nodoc\ _ClosedConnections
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h

  be server_closed(sent: USize, received: USize) =>
    _h.assert_true(
      received < sent,
      "the server got " + received.string() + " of " + sent.string())
    _h.complete_action("server closed")

actor \nodoc\ _CloseClient is _EarlyClient
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  let _listener: _EarlyListener
  let _in_unthrottled: Bool
  var _completed: Bool = false
  var _closed: USize = 0

  new create(
    h': TestHelper,
    port: String,
    listener: _EarlyListener,
    in_unthrottled: Bool)
  =>
    _h = h'
    _listener = listener
    _in_unthrottled = in_unthrottled
    _http = connect(port)

  fun h(): TestHelper => _h
  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_response_complete() =>
    assert_throttled()
    _completed = true
    if not _in_unthrottled then
      let next = _http.send_request(Request.get("/next").build())
      _h.assert_true(next is SendRequestQueued)
      _http.close()
    end
    _listener.resume()

  fun ref on_unthrottled() =>
    if _in_unthrottled and _completed then _http.close() end

  fun ref on_closed() =>
    _closed = _closed + 1
    _h.assert_eq[USize](1, _closed)
    _http.close()
    let next = _http.send_request(Request.get("/next").build())
    _h.assert_true(next is ConnectionClosed)
    _h.complete_action("client closed")

class \nodoc\ iso _TestNextRequestWaitsForUpload is UnitTest
  """
  A request that follows an early response is sent after the rest of the upload,
  and gets its own response.
  """
  fun name(): String => "early_response/next_request_waits"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener) =>
          h.dispose_when_done(_ReuseClient(h, port, listener))
        })
    h.dispose_when_done(listener)

actor \nodoc\ _ReuseClient is _EarlyClient
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  let _listener: _EarlyListener
  var _collector: ResponseCollector = ResponseCollector
  var _responses: USize = 0

  new create(h': TestHelper, port: String, listener: _EarlyListener) =>
    _h = h'
    _listener = listener
    _http = connect(port)

  fun h(): TestHelper => _h
  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_response(response: Response val) =>
    _collector = ResponseCollector .> set_response(response)

  fun ref on_body_chunk(data: Array[U8] val) =>
    _collector.add_chunk(data)

  fun ref on_response_complete() =>
    _responses = _responses + 1
    if _responses == 1 then
      assert_throttled()
      let next = Request.get("/next").build()
      _h.assert_true(_http.send_request(next) is SendRequestQueued)
      _h.assert_true(_http.send_request(next) is ResponsePending)
      _listener.resume()
    else
      try
        let response = _collector.build()?
        _h.assert_eq[U16](200, response.status)
        _h.assert_eq[String](
          "GET /next HTTP/1.1",
          String.from_array(response.body))
      else
        _h.fail("no second response")
      end
      _h.complete(true)
    end

  fun ref on_closed() =>
    _h.assert_eq[USize](2, _responses, "closed before the second response")
    _h.complete(true)

class \nodoc\ iso _TestWaitingUploadThrottlesAgain is UnitTest
  """
  When the request that waits fills the send buffer again, the application gets
  `on_unthrottled()` for the first one before the next `on_throttled()`.
  """
  fun name(): String => "early_response/waiting_upload_throttles_again"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener) =>
          h.dispose_when_done(_TwoUploadsClient(h, port, listener))
        })
    h.dispose_when_done(listener)

actor \nodoc\ _TwoUploadsClient is _EarlyClient
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  let _listener: _EarlyListener
  var _throttled: Bool = false
  var _count: USize = 0
  var _before_second: USize = 0
  var _responses: USize = 0

  new create(h': TestHelper, port: String, listener: _EarlyListener) =>
    _h = h'
    _listener = listener
    _http = connect(port)

  fun h(): TestHelper => _h
  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_throttled() =>
    _h.assert_false(_throttled, "on_throttled twice in a row")
    _throttled = true
    _count = _count + 1

  fun ref on_unthrottled() =>
    _h.assert_true(_throttled, "on_unthrottled twice in a row")
    _throttled = false

  fun ref on_response_complete() =>
    _responses = _responses + 1
    if _responses == 1 then
      assert_throttled()
      _before_second = _count
      let next = _http.send_request(_EarlyResponseKit.upload())
      _h.assert_true(next is SendRequestQueued)
      _listener.resume()
    else
      _h.assert_true(_count > _before_second, "the second one must throttle")
      _h.complete(true)
    end

class \nodoc\ iso _TestResponseWhileRequestWaits is UnitTest
  """
  A second response that arrives before the second request is sent isn't the
  response to it. The connection closes, and the application gets nothing of
  that response, with or without a body.
  """
  let _body: String

  new iso create(body: String) =>
    _body = body

  fun name(): String =>
    "early_response/response_while_request_waits/" +
    if _body == "" then "no_body" else "body" end

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let second = _EarlyResponseKit.response("408 Request Timeout", _body)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener)(second) =>
          h.dispose_when_done(
            _WaitingClient(h, port, {() => listener.say(second) }))
        })
    h.dispose_when_done(listener)

class \nodoc\ iso _TestResponseBeforeUploadIsSent is UnitTest
  """
  The second request also waits after `on_unthrottled()`, as long as a part of
  the upload before it isn't sent. A response that arrives then isn't the
  response to it.
  """
  fun name(): String => "early_response/response_before_upload_is_sent"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener) =>
          let second = _EarlyResponseKit.response("408 Request Timeout", "late")
          h.dispose_when_done(
            _WaitingClient(
              h,
              port,
              {() => listener.read_some() },
              {() => listener.say(second) }))
        })
    h.dispose_when_done(listener)

class \nodoc\ iso _TestRemoteCloseWhileRequestWaits is UnitTest
  """
  When the server closes the connection while a request waits, the application
  gets `on_closed()` once.
  """
  fun name(): String => "early_response/remote_close_while_request_waits"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response("422 Unprocessable Content", "nope"),
        {(port, listener) =>
          h.dispose_when_done(
            _WaitingClient(h, port, {() => listener.hang_up() }))
        })
    h.dispose_when_done(listener)

actor \nodoc\ _WaitingClient is _EarlyClient
  """
  Sends a request after an early response, and expects the connection to close
  while that request waits. `then_do` runs when it waits, and `on_writable` when
  the connection isn't throttled anymore after that.
  """
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  let _then: {()} val
  let _on_writable: {()} val
  var _accepted: Bool = false
  var _unthrottled: Bool = false
  var _responses: USize = 0
  var _body: USize = 0
  var _completed: USize = 0
  var _closed: USize = 0

  new create(
    h': TestHelper,
    port: String,
    then_do: {()} val,
    on_writable: {()} val = {() => None })
  =>
    _h = h'
    _then = then_do
    _on_writable = on_writable
    _http = connect(port)

  fun h(): TestHelper => _h
  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_response(response: Response val) =>
    _responses = _responses + 1

  fun ref on_body_chunk(data: Array[U8] val) =>
    _body = _body + data.size()

  fun ref on_response_complete() =>
    _completed = _completed + 1
    if _completed == 1 then
      assert_throttled()
      let next = _http.send_request(Request.get("/next").build())
      _accepted = next is SendRequestQueued
      _then()
    end

  fun ref on_unthrottled() =>
    if _accepted and not _unthrottled then
      _unthrottled = true
      _on_writable()
    end

  fun ref on_closed() =>
    _closed = _closed + 1
    finish()

  be finish() =>
    _h.assert_true(_accepted, "the second request must wait")
    _h.assert_eq[USize](1, _responses, "on_response")
    _h.assert_eq[USize](4, _body, "on_body_chunk")
    _h.assert_eq[USize](1, _completed, "on_response_complete")
    _h.assert_eq[USize](1, _closed, "on_closed")
    _h.complete(true)

class \nodoc\ iso _TestRequestAfterRemoteClose is UnitTest
  """
  When the end of the connection completes a response, `send_request()` returns
  `ConnectionClosed` from then on, and `on_closed()` is called once.
  """
  fun name(): String => "early_response/request_after_remote_close"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let listener =
      _ClosingListener(
        h,
        {(port) => h.dispose_when_done(_RemoteCloseClient(h, port)) })
    h.dispose_when_done(listener)

actor \nodoc\ _ClosingListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _client: {(String)} val

  new create(h: TestHelper, client: {(String)} val) =>
    _h = h
    _client = client
    _tcp_listener =
      TCPListener(
        TCPListenAuth(h.env.root), _EarlyResponseKit.host(), "0", this)

  fun ref _listener(): TCPListener => _tcp_listener

  fun ref _on_accept(fd: U32): _ClosingServer => _ClosingServer(_h, fd)

  fun ref _on_listening() =>
    _client(_tcp_listener.local_address().port().string())

  fun ref _on_listen_failure() =>
    _h.fail("listener failed to start")
    _h.complete(false)

  be dispose() => _tcp_listener.close()

actor \nodoc\ _ClosingServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper

  new create(h: TestHelper, fd: U32) =>
    _h = h
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection => _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("server connection failed to start")
    _h.complete(false)

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _tcp_connection.send("HTTP/1.1 200 OK\r\n\r\nuntil the end")
    _tcp_connection.close()
    KeepReading

actor \nodoc\ _RemoteCloseClient is _EarlyClient
  var _http: HTTPClientConnection = HTTPClientConnection.none()
  let _h: TestHelper
  var _completed: USize = 0
  var _closed: USize = 0

  new create(h': TestHelper, port: String) =>
    _h = h'
    _http = connect(port)

  fun h(): TestHelper => _h
  fun ref _http_client_connection(): HTTPClientConnection => _http

  fun ref on_connected() =>
    _http.send_request(Request.get("/first").build())

  fun ref on_response_complete() =>
    _completed = _completed + 1
    _check_closed("on_response_complete")

  fun ref on_closed() =>
    _closed = _closed + 1
    _check_closed("on_closed")
    finish()

  fun ref _check_closed(where': String) =>
    let result = _http.send_request(Request.get("/next").build())
    _h.assert_true(result is ConnectionClosed, where')

  be finish() =>
    _h.assert_eq[USize](1, _completed)
    _h.assert_eq[USize](1, _closed)
    _h.complete(true)

class \nodoc\ iso _TestEarlyRedirect is UnitTest
  """
  A redirect that arrives before the server has read the upload is followed on a
  new connection, although the server never reads the rest. That's also the case
  if the target has the same origin. The receiver gets `on_unthrottled()` for
  the connection that is gone.
  """
  let _same_origin: Bool

  new iso create(same_origin: Bool) =>
    _same_origin = same_origin

  fun name(): String =>
    "early_response/redirect/" +
    if _same_origin then "same_origin" else "cross_origin" end

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    if _same_origin then
      _start(h, "/target")
    else
      let self: _TestEarlyRedirect tag = this
      let target =
        _EarlyListener(
          h,
          "",
          {(port, listener) =>
            self._start(
              h, "http://" + _EarlyResponseKit.host() + ":" + port + "/target")
          })
      h.dispose_when_done(target)
    end

  fun tag _start(h: TestHelper, location: String) =>
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response(
          "303 See Other", "", "Location: " + location + "\r\n"),
        {(port, listener) => h.dispose_when_done(_RedirectClient(h, port)) })
    h.dispose_when_done(listener)

class \nodoc\ iso _TestEarlyRedirectToPlaceholder is UnitTest
  """
  A redirect factory can return `HTTPClientConnection.none()`. What is left to
  report about the old connection's upload then goes nowhere, and the program
  goes on.
  """
  fun name(): String => "early_response/redirect/placeholder"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let listener =
      _EarlyListener(
        h,
        _EarlyResponseKit.response(
          "303 See Other", "", "Location: http://other.example/\r\n"),
        {(port, listener) => h.dispose_when_done(_PlaceholderClient(h, port)) })
    h.dispose_when_done(listener)

actor \nodoc\ _PlaceholderClient is (_EarlyClient & RedirectFollowerNotify)
  var _http: RedirectFollower = RedirectFollower.none()
  let _h: TestHelper

  new create(h': TestHelper, port: String) =>
    _h = h'
    _http =
      RedirectFollower(
        connect(port),
        this,
        {ref(target: uri.URI val)(client = this): HTTPClientConnection =>
          client.replaced()
          HTTPClientConnection.none()
        },
        5,
        Origin(false, _EarlyResponseKit.host(), port))

  fun h(): TestHelper => _h

  fun ref _http_client_connection(): HTTPClientConnection =>
    _http.connection()

  fun ref on_connected() =>
    _http.connection()._connection().set_so_sndbuf(16384)
    _http.send_request(_EarlyResponseKit.upload())

  be replaced() =>
    // The messages about the old connection are in front of this one.
    _h.complete(true)

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("connection failed")
    _h.complete(false)

  fun ref on_parse_error(err: ParseError) =>
    _h.fail("parse error")
    _h.complete(false)

actor \nodoc\ _RedirectClient is (_EarlyClient & RedirectFollowerNotify)
  var _http: RedirectFollower = RedirectFollower.none()
  let _h: TestHelper
  var _collector: ResponseCollector = ResponseCollector
  var _throttled: USize = 0
  var _unthrottled: USize = 0

  new create(h': TestHelper, port: String) =>
    _h = h'
    let auth = TCPConnectAuth(_h.env.root)
    let factory =
      {ref(target: uri.URI val)(auth, client = this): HTTPClientConnection =>
        let o = Origin.from_uri(target)
        HTTPClientConnection(
          auth, o.host, o.port, client, ClientConnectionConfig)
      }
    _http =
      RedirectFollower(
        connect(port),
        this,
        factory,
        5,
        Origin(false, _EarlyResponseKit.host(), port))

  fun h(): TestHelper => _h

  fun ref _http_client_connection(): HTTPClientConnection =>
    _http.connection()

  fun ref on_connected() =>
    _http.connection()._connection().set_so_sndbuf(16384)
    _http.send_request(_EarlyResponseKit.upload())

  fun ref on_throttled() =>
    _throttled = _throttled + 1
    _h.assert_eq[USize](_throttled, _unthrottled + 1, "on_throttled twice")

  fun ref on_unthrottled() =>
    _unthrottled = _unthrottled + 1

  fun ref on_response(response: Response val) =>
    _collector = ResponseCollector .> set_response(response)

  fun ref on_body_chunk(data: Array[U8] val) =>
    _collector.add_chunk(data)

  fun ref on_response_complete() =>
    try
      let response = _collector.build()?
      _h.assert_eq[U16](200, response.status)
      _h.assert_eq[String](
        "GET /target HTTP/1.1",
        String.from_array(response.body))
    else
      _h.fail("no response")
    end
    _h.assert_true(_throttled > 0, "the send buffer must have been full")
    _h.assert_eq[USize](_throttled, _unthrottled)
    _h.complete(true)

  fun ref on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail("connection failed")
    _h.complete(false)

  fun ref on_parse_error(err: ParseError) =>
    _h.fail("parse error")
    _h.complete(false)

  fun ref on_redirect_error(err: RedirectError) =>
    _h.fail("redirect error")
    _h.complete(false)

  fun ref on_closed() =>
    _h.fail("closed before the redirect was followed")
    _h.complete(false)

class \nodoc\ iso _TestCloseInCallbacks is UnitTest
  """
  After `close()` in `on_response()` or `on_body_chunk()`, `on_closed()` is the
  last callback, although the rest of the response has arrived.
  """
  fun name(): String => "http_client_connection/close_in_callbacks"

  fun apply(h: TestHelper) =>
    let config = _ParserConfig
    for (in_body, response) in
      [ as (Bool, String):
        (false, _EarlyResponseKit.response("200 OK", ""))
        (true, _EarlyResponseKit.response("200 OK", "body"))
        ( true,
          "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" +
          "4\r\nbody\r\n0\r\n\r\n" )
        ( true,
          "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" +
          "4\r\nbody, and no end of the chunk" )
      ].values()
    do
      let handler: _StoppingHandler ref = _StoppingHandler(in_body)
      let parser = _ResponseParser(handler, config)
      handler.parser = parser
      parser.parse(response.array().clone())
      h.assert_true(handler.stopped, response)
      h.assert_false(handler.called_after_stop, response)
    end

class \nodoc\ _StoppingHandler is _ResponseParserNotify
  """
  Stops the parser in `response_received()` or `body_chunk()`, as `close()`
  does.
  """
  let _in_body: Bool
  var parser: (_ResponseParser | None) = None
  var stopped: Bool = false
  var called_after_stop: Bool = false

  new create(in_body: Bool) =>
    _in_body = in_body

  fun ref _stop() =>
    stopped = true
    match parser
    | let p: _ResponseParser => p.stop()
    end

  fun ref response_received(
    status: U16,
    reason: String val,
    version: Version,
    headers: Headers val)
  =>
    if not _in_body then _stop() end

  fun ref body_chunk(data: Array[U8] val) =>
    if stopped then called_after_stop = true else _stop() end

  fun ref response_complete() =>
    if stopped then called_after_stop = true end

  fun ref parse_error(err: ParseError) =>
    if stopped then called_after_stop = true end

class \nodoc\ iso _TestFollowerRefusedRequest is UnitTest
  """
  A request that the connection refuses doesn't replace the one that a redirect
  is decided for.
  """
  fun name(): String => "redirect_follower/refused_request"

  fun apply(h: TestHelper) =>
    let receiver: _RecordingReceiver ref = _RecordingReceiver
    let factory: _RecordingFactory ref = _RecordingFactory
    let conn = HTTPClientConnection.none()
    conn._handle_throttled()
    let follower =
      RedirectFollower._for_test(
        conn, receiver, factory, 5, Origin(false, "example.com", "80"))
    let first = Request.get("/a/first").build()
    let second = Request.get("/b/second").build()
    h.assert_true(follower.send_request(first) is SendRequestQueued)
    h.assert_true(follower.send_request(second) is ResponsePending)
    // The target is relative to the path of the request.
    follower.on_response(_RedirectTestKit.response(303, "next"))
    follower.on_response_complete()
    h.assert_eq[String]("/a/next", factory.path)

class \nodoc\ iso _TestFollowerStillThrottled is UnitTest
  """
  If the connection that replaces a throttled one is throttled too, the receiver
  gets no `on_unthrottled()` until that one can send. Until it is connected, the
  follower accepts no other request.
  """
  fun name(): String => "redirect_follower/still_throttled"

  fun apply(h: TestHelper) =>
    let receiver: _RecordingReceiver ref = _RecordingReceiver
    let factory: _RecordingFactory ref = _RecordingFactory
    let conn = HTTPClientConnection.none()
    let follower =
      RedirectFollower._for_test(
        conn,
        receiver,
        factory,
        5,
        Origin(false, "example.com", "80"),
        Request.get("/first").build())
    follower.on_throttled()
    follower.on_response(
      _RedirectTestKit.response(303, "http://other.example/target"))
    follower.on_response_complete()
    let early = follower.send_request(Request.get("/early").build())
    h.assert_true(early is ResponsePending, "the redirect goes first")
    factory.connection._handle_throttled()
    follower.on_connected()
    h.assert_eq[USize](1, receiver.throttled)
    h.assert_eq[USize](0, receiver.unthrottled)
    follower.on_unthrottled()
    h.assert_eq[USize](1, receiver.unthrottled)

class \nodoc\ _RecordingFactory is RedirectConnectionFactory
  var connection: HTTPClientConnection = HTTPClientConnection.none()
  var path: String = ""

  fun ref apply(target: uri.URI val): HTTPClientConnection =>
    path = target.path
    connection = HTTPClientConnection.none()
    connection
