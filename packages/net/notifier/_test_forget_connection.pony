use "files"
use net = ".."
use "pony_test"

class \nodoc\ iso _TestNotifierForgetsClosedConnection is UnitTest
  """
  The listener keeps a connection while it's open, and forgets it when it
  closes.
  """
  fun name(): String => "net/notifier/ForgetsClosedConnection"

  fun apply(h: TestHelper) =>
    h.expect_action("open: 1")
    h.expect_action("ended: 0")
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      TCPListener(
        net.TCPListenAuth(h.env.root),
        recover _TestNFListenNotify(h) end,
        ifdef linux then "127.0.0.2" else "localhost" end,
        "0"))

class \nodoc\ iso _TestNotifierForgetsFailedConnection is UnitTest
  """
  The listener forgets a connection that fails to start, here because the client
  doesn't use TLS.
  """
  fun name(): String => "net/notifier/ForgetsFailedConnection"

  fun apply(h: TestHelper) ? =>
    let file_auth = FileAuth(h.env.root)
    let ctx =
      recover val
        net.SSLContext
          .> set_authority(FilePath(file_auth, "assets/cert.pem"))?
          .> set_cert(
            FilePath(file_auth, "assets/cert.pem"),
            FilePath(file_auth, "assets/key.pem"))?
          .> set_client_verify(false)
          .> set_server_verify(false)
      end
    h.expect_action("ended: 0")
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      TCPListener.ssl(
        net.TCPListenAuth(h.env.root),
        recover _TestNFListenNotify(h) end,
        ctx,
        ifdef linux then "127.0.0.2" else "localhost" end,
        "0"))

class \nodoc\ iso _TestNotifierCloseClosesConnection is UnitTest
  """
  A listener closes its open connections when it closes.
  """
  fun name(): String => "net/notifier/CloseClosesConnection"

  fun apply(h: TestHelper) =>
    h.expect_action("open: 1")
    h.expect_action("client closed")
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      TCPListener(
        net.TCPListenAuth(h.env.root),
        recover _TestNFListenNotify(h where close_when_open = true) end,
        ifdef linux then "127.0.0.2" else "localhost" end,
        "0"))

class \nodoc\ iso _TestNotifierCloseInOnConnected is UnitTest
  """
  Closing the listener in `on_connected` also closes the connection that the
  listener is about to make.
  """
  fun name(): String => "net/notifier/CloseInOnConnected"

  fun apply(h: TestHelper) =>
    h.expect_action("client closed")
    h.long_test(5_000_000_000)
    h.dispose_when_done(
      TCPListener(
        net.TCPListenAuth(h.env.root),
        recover _TestNFListenNotify(h where close_in_connected = true) end,
        ifdef linux then "127.0.0.2" else "localhost" end,
        "0"))

class \nodoc\ _TestNFListenNotify is TCPListenNotify
  let _h: TestHelper
  let _close_when_open: Bool
  let _close_in_connected: Bool

  new create(
    h: TestHelper,
    close_when_open: Bool = false,
    close_in_connected: Bool = false)
  =>
    _h = h
    _close_when_open = close_when_open
    _close_in_connected = close_in_connected

  fun ref on_listening(listen: TCPListener ref) =>
    let client =
      ClientTCPConnection(
        net.TCPConnectAuth(_h.env.root),
        recover
          _TestNFClientNotify(_h, not (_close_when_open or _close_in_connected))
        end,
        ifdef linux then "127.0.0.2" else "localhost" end,
        listen.local_address().port().string())
    _h.dispose_when_done(client)

  fun ref on_not_listening(listen: TCPListener ref) =>
    _h.fail("Unable to open listener")
    _h.complete(false)

  fun ref on_connected(listen: TCPListener ref):
    ServerTCPConnectionNotify iso^
  =>
    if _close_in_connected then listen.close() end
    recover _TestNFServerNotify(_h, listen, _close_when_open) end

class \nodoc\ _TestNFServerNotify is ServerTCPConnectionNotify
  let _h: TestHelper
  let _listener: TCPListener
  let _close_listener: Bool

  new create(h: TestHelper, listener: TCPListener, close_listener: Bool) =>
    _h = h
    _listener = listener
    _close_listener = close_listener

  fun ref on_accepted(conn: ServerTCPConnection ref) =>
    _report("open: ")
    if _close_listener then _listener.dispose() end

  fun ref on_received(conn: ServerTCPConnection ref, data: Array[U8] iso)
    : net.ReadAction
  =>
    conn.close()
    net.KeepReading

  fun ref on_closed(conn: ServerTCPConnection ref) =>
    _report("ended: ")

  fun ref on_start_failure(conn: ServerTCPConnection ref,
    reason: net.StartFailureReason)
  =>
    _report("ended: ")

  fun _report(event: String) =>
    let h = _h
    _listener._count_servers({(n) => h.complete_action(event + n.string()) })

class \nodoc\ _TestNFClientNotify is ClientTCPConnectionNotify
  let _h: TestHelper
  let _write: Bool

  new create(h: TestHelper, write: Bool) =>
    _h = h
    _write = write

  fun ref on_connected(conn: ClientTCPConnection ref) =>
    if _write then conn.write("this isn't a TLS handshake") end

  fun ref on_closed(conn: ClientTCPConnection ref) =>
    _h.complete_action("client closed")

  fun ref on_connect_failed(conn: ClientTCPConnection ref,
    reason: net.ConnectionFailureReason)
  =>
    _h.fail("client failed to connect")
    _h.complete(false)
