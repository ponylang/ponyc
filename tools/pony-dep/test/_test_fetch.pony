use "files"
use "net"
use "pony_test"

use dep = ".."

actor \nodoc\ _TestFetchListener is TCPListenerActor
  """
  Fetches from a server that sends `response`. Expects one failure, with
  `expected` as its message. The server closes the connection after the response
  if `close` is true.
  """
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _response: String val
  let _expected: String val
  let _close: Bool
  embed _servers: Array[_TestFetchServer] = Array[_TestFetchServer]

  new create(
    h: TestHelper,
    response: String val,
    expected: String val,
    close: Bool = true)
  =>
    _h = h
    _response = response
    _expected = expected
    _close = close
    _tcp_listener =
      TCPListener(TCPListenAuth(h.env.root), "127.0.0.1", "0", this)

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_accept(fd: U32): _TestFetchServer =>
    let server = _TestFetchServer(fd, _h, _response, _close)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    dep.Fetch(
      _h.env,
      _TestFetchNotify(_h, _expected),
      "http://127.0.0.1:" + consume port + "/pkg.par",
      "pony-dep-test-fetch-unused")

  fun ref _on_listen_failure() =>
    _h.fail("Unable to open test fetch listener")
    _h.complete(false)

  fun ref _on_closed() =>
    for s in _servers.values() do
      s.dispose()
    end

actor \nodoc\ _TestFetchServer
  is (TCPConnectionActor & ServerLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper
  let _response: String val
  let _close: Bool

  new create(fd: U32, h: TestHelper, response: String val, close: Bool) =>
    _h = h
    _response = response
    _close = close
    _tcp_connection =
      TCPConnection.server(TCPServerAuth(h.env.root), fd, this, this)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _h.fail("Test fetch server start failed")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    if _response != "" then _tcp_connection.send(_response) end
    if _close then _tcp_connection.close() end
    KeepReading

  fun ref _on_closed() =>
    _h.complete_action("connection closed")

actor \nodoc\ _TestFetchNotify is dep.FetchNotify
  let _h: TestHelper
  let _expected: String val
  var _failed: Bool = false

  new create(h: TestHelper, expected: String val) =>
    _h = h
    _expected = expected

  be fetch_failed(err: dep.FetchError) =>
    _h.assert_false(_failed, "a second result: " + err.message)
    _failed = true
    _h.assert_eq[String](_expected, err.message)
    _h.complete_action("failure reported")

  be fetch_succeeded() =>
    _h.fail("unexpected fetch_succeeded")

primitive \nodoc\ _TestFetch
  fun apply(
    h: TestHelper,
    response: String val,
    expected: String val,
    close: Bool = true)
  =>
    h.expect_action("failure reported")
    h.expect_action("connection closed")
    h.long_test(10_000_000_000)
    h.dispose_when_done(_TestFetchListener(h, response, expected, close))

class \nodoc\ iso _TestFetchClosedWithoutResponse is UnitTest
  fun name(): String => "Fetch fails when the server closes without a response"

  fun apply(h: TestHelper) =>
    _TestFetch(h, "", "connection closed before the download finished")

class \nodoc\ iso _TestFetchClosedInResponse is UnitTest
  fun name(): String => "Fetch fails when the server closes in a response"

  fun apply(h: TestHelper) =>
    _TestFetch(
      h,
      "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nabc",
      "connection closed before the download finished")

class \nodoc\ iso _TestFetchReportsOneResult is UnitTest
  """
  Closing the connection after a failure doesn't report another one.
  """
  fun name(): String => "Fetch reports one result"

  fun apply(h: TestHelper) =>
    _TestFetch(
      h,
      "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n",
      "HTTP 404 Not Found"
      where close = false)
