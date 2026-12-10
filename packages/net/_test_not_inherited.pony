use "pony_test"

use @fcntl[I32](fd: U32, cmd: I32, ...) if posix
use @GetHandleInformation[Bool](handle: USize, flags: Pointer[U32])
  if windows

class \nodoc\ iso _TestSocketsNotInherited is UnitTest
  """
  A listening socket, a socket it accepts and a UDP socket are all
  close-on-exec (POSIX) or not inheritable (Windows), so a child process
  started outside `StartProcess` doesn't get them.
  """
  fun name(): String => "net/SocketsNotInherited"

  fun apply(h: TestHelper) =>
    h.expect_action("listener")
    h.expect_action("accepted")
    h.expect_action("udp")
    h.dispose_when_done(_NotInheritedListener(h))
    h.dispose_when_done(_NotInheritedUDP(h))
    h.long_test(5_000_000_000)

primitive \nodoc\ _NotInherited
  fun apply(h: TestHelper, fd: U32, what: String) =>
    if not h.assert_true(fd != U32.max_value(), what + " has no descriptor")
    then
      return
    end

    ifdef posix then
      let flags = @fcntl(fd, _FGETFD())
      if h.assert_true(flags >= 0, what + ": fcntl(F_GETFD) failed") then
        h.assert_true(
          (flags and _FDCLOEXEC()) != 0,
          what + " isn't close-on-exec")
      end
    elseif windows then
      var flags: U32 = 0
      if h.assert_true(
        @GetHandleInformation(fd.usize(), addressof flags),
        what + ": GetHandleInformation failed")
      then
        h.assert_true(
          (flags and _HANDLEFLAGINHERIT()) == 0,
          what + " is inheritable")
      end
    end

primitive \nodoc\ _FGETFD
  fun apply(): I32 => 1

primitive \nodoc\ _FDCLOEXEC
  fun apply(): I32 => 1

primitive \nodoc\ _HANDLEFLAGINHERIT
  fun apply(): U32 => 1

actor \nodoc\ _NotInheritedListener is TCPListenerActor
  var _tcp_listener: TCPListener = TCPListener.none()
  let _h: TestHelper
  let _servers: Array[_TestDoNothingServerActor] = _servers.create()
  var _client: (_NotInheritedClient | None) = None

  new create(h: TestHelper) =>
    _h = h
    _tcp_listener =
      TCPListener(TCPListenAuth(_h.env.root), "localhost", "0", this)

  fun ref _listener(): TCPListener =>
    _tcp_listener

  fun ref _on_listening() =>
    _NotInherited(_h, _tcp_listener._os_descriptor(), "listening socket")
    _h.complete_action("listener")
    let port = _tcp_listener.local_address().port().string()
    _client = _NotInheritedClient(_h, port)

  fun ref _on_listen_failure() =>
    _h.fail_action("listener")

  fun ref _on_accept(fd: U32): _TestDoNothingServerActor =>
    _NotInherited(_h, fd, "accepted socket")
    _h.complete_action("accepted")
    let server = _TestDoNothingServerActor(fd, _h)
    _servers.push(server)
    server

  fun ref _on_closed() =>
    match _client
    | let c: _NotInheritedClient => c.dispose()
    end
    for server in _servers.values() do
      server.dispose()
    end

actor \nodoc\ _NotInheritedClient
  is (TCPConnectionActor & ClientLifecycleEventReceiver)
  var _tcp_connection: TCPConnection = TCPConnection.none()
  let _h: TestHelper

  new create(h: TestHelper, port: String) =>
    _h = h
    _tcp_connection =
      TCPConnection.client(
        TCPConnectAuth(_h.env.root),
        "localhost",
        port,
        "",
        this,
        this)

  fun ref _connection(): TCPConnection =>
    _tcp_connection

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _h.fail_action("accepted")

actor \nodoc\ _NotInheritedUDP is (UDPSocketActor & UDPLifecycleEventReceiver)
  var _udp: UDPSocket = UDPSocket.none()
  let _h: TestHelper

  new create(h: TestHelper) =>
    _h = h
    _udp = UDPSocket(UDPAuth(_h.env.root), "", "0", this, this)

  fun ref _socket(): UDPSocket =>
    _udp

  fun ref _on_bound() =>
    _NotInherited(_h, _udp._os_descriptor(), "UDP socket")
    _h.complete_action("udp")

  fun ref _on_bind_failure() =>
    _h.fail_action("udp")
