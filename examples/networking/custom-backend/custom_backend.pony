"""
Demonstrates a program's own TCP backend.

A backend is the object a `TCPListener` or a `TCPConnection` uses to call the
runtime's socket functions. `RuntimeBackend` is the default. A program can
pass its own class as the `TCP` type argument, and the listener or connection
then makes one instance of that class for itself.

`UppercaseBackend` here does its socket work with a `RuntimeBackend` and
changes the bytes it receives to upper case. Making a `RuntimeBackend` needs a
`TCPBackendAuth`. The program never makes one: the listener and the
connections are given only a `TCPListenAuth`, a `TCPServerAuth` and a
`TCPConnectAuth`, and each passes a `TCPBackendAuth` to the constructor of the
backend it makes.

The program has no reference to a backend that a listener or connection
made. The change to the data is the only output that shows the backend ran.
The client sends a line in lower case and the server prints it in upper case.
The server answers in lower case and the client prints the answer in upper
case. Then the program closes both connections and the listener, and ends.
"""
use "net"

actor Main
  new create(env: Env) =>
    Listener(TCPListenAuth(env.root), TCPConnectAuth(env.root), env.out)

class UppercaseBackend is TCPBackend
  """
  A TCP backend that changes received bytes to upper case. Every other
  operation goes to a `RuntimeBackend` unchanged.
  """
  let _real: RuntimeBackend

  new create(auth: TCPBackendAuth) =>
    _real = RuntimeBackend(auth)

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
  =>
    """
    Receive bytes and change the lower-case ASCII letters among them to upper
    case.
    """
    (let result, let count, let filled) =
      _real.receive(event, consume buffer, offset)
    let received: Array[U8] iso = consume filled
    if result is SocketResultOk then
      var i = offset
      while i < (offset + count) do
        // `i` is inside the array, so neither access raises an error.
        try
          let byte = received(i)?
          if (byte >= 'a') and (byte <= 'z') then
            received(i)? = byte - 0x20
          end
        end
        i = i + 1
      end
    end
    (result, count, consume received)

  fun ref listen(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    _real.listen(host, port, ip_version)

  fun ref accept(event: AsioEventID): I32 =>
    _real.accept(event)

  fun ref close(fd: U32) =>
    _real.close(fd)

  fun ref connect(
    host: String,
    port: String,
    from: String,
    asio_flags: U32,
    ip_version: IPVersion = DualStack)
    : Array[AsioEventID]
  =>
    _real.connect(host, port, from, asio_flags, ip_version)

  fun ref keepalive(fd: U32, secs: U32) =>
    _real.keepalive(fd, secs)

  fun ref peername(fd: U32, ip: NetAddress tag): Bool =>
    _real.peername(fd, ip)

  fun ref shutdown(fd: U32) =>
    _real.shutdown(fd)

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool =>
    _real.sockname(fd, ip)

  fun ref sendv(event: AsioEventID,
    data: Array[ByteSeq] box,
    from: USize,
    count: USize,
    first_buffer_byte_offset: USize = 0)
    : (SocketResult, USize) ?
  =>
    _real.sendv(event, data, from, count, first_buffer_byte_offset)?

  fun is_socket_connected(fd: U32): Bool =>
    _real.is_socket_connected(fd)

  fun ref writev_max(): I32 =>
    _real.writev_max()

actor Listener is TCPListenerActor[UppercaseBackend]
  """
  Listens on a port the OS picks and starts the client once listening.
  """
  var _tcp_listener: TCPListener[UppercaseBackend] =
    TCPListener[UppercaseBackend].none()
  let _out: OutStream
  let _connect_auth: TCPConnectAuth
  let _server_auth: TCPServerAuth
  let _servers: Array[Server] = Array[Server]

  new create(listen_auth: TCPListenAuth,
    connect_auth: TCPConnectAuth,
    out: OutStream)
  =>
    _connect_auth = connect_auth
    _out = out
    _server_auth = TCPServerAuth(listen_auth)
    _tcp_listener =
      TCPListener[UppercaseBackend](listen_auth, "127.0.0.1", "0", this)

  fun ref _listener(): TCPListener[UppercaseBackend] =>
    _tcp_listener

  fun ref _on_accept(fd: U32): Server =>
    let server = Server(_server_auth, fd, _out)
    _servers.push(server)
    server

  fun ref _on_listening() =>
    let port = _tcp_listener.local_address().port().string()
    _out.print("Listener: listening on port " + port)
    Client(_connect_auth, port, this, _out)

  fun ref _on_listen_failure() =>
    _out.print("Listener: unable to listen")

  fun ref _on_closed() =>
    for server in _servers.values() do
      server.dispose()
    end
    _out.print("Listener: closed")

actor Server
  is (TCPConnectionActor[UppercaseBackend]
    & ServerLifecycleEventReceiver[UppercaseBackend])
  """
  Prints what it receives and answers once.
  """
  var _tcp_connection: TCPConnection[UppercaseBackend] =
    TCPConnection[UppercaseBackend].none()
  let _out: OutStream
  var _answered: Bool = false

  new create(auth: TCPServerAuth, fd: U32, out: OutStream) =>
    _out = out
    _tcp_connection =
      TCPConnection[UppercaseBackend].server(auth, fd, this, this)

  fun ref _connection(): TCPConnection[UppercaseBackend] =>
    _tcp_connection

  fun ref _on_start_failure(reason: StartFailureReason) =>
    _out.print("Server: unable to start")

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _out.print("Server received: " + String.from_array(consume data))
    if not _answered then
      _answered = true
      _tcp_connection.send("hello from the server")
    end
    KeepReading

actor Client
  is (TCPConnectionActor[UppercaseBackend]
    & ClientLifecycleEventReceiver[UppercaseBackend])
  """
  Sends one line, prints the answer, and closes the connection and the
  listener.
  """
  var _tcp_connection: TCPConnection[UppercaseBackend] =
    TCPConnection[UppercaseBackend].none()
  let _listener: Listener
  let _out: OutStream

  new create(auth: TCPConnectAuth,
    port: String,
    listener: Listener,
    out: OutStream)
  =>
    _listener = listener
    _out = out
    _tcp_connection =
      TCPConnection[UppercaseBackend].client(
        auth,
        "127.0.0.1",
        port,
        "",
        this,
        this)

  fun ref _connection(): TCPConnection[UppercaseBackend] =>
    _tcp_connection

  fun ref _on_connected() =>
    _tcp_connection.send("hello from the client")

  fun ref _on_connection_failure(reason: ConnectionFailureReason) =>
    _out.print("Client: unable to connect")
    _listener.dispose()

  fun ref _on_received(data: Array[U8] iso): ReadAction =>
    _out.print("Client received: " + String.from_array(consume data))
    _tcp_connection.close()
    _listener.dispose()
    KeepReading
