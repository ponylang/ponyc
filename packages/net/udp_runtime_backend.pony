use @pony_os_listen_udp[AsioEventID](
  host: Pointer[U8] tag,
  port: Pointer[U8] tag)
use @pony_os_listen_udp4[AsioEventID](
  host: Pointer[U8] tag,
  port: Pointer[U8] tag)
use @pony_os_listen_udp6[AsioEventID](
  host: Pointer[U8] tag,
  port: Pointer[U8] tag)
use @pony_os_sendto[U8](fd: U32,
  data: Pointer[U8] tag,
  size: USize,
  to: NetAddress box,
  count_out: Pointer[USize])

class UDPRuntimeBackend is UDPBackend
  """
  Wrappers for the runtime's `pony_os_*` UDP functions.

  The functions that take a descriptor work on any descriptor number. They do
  not check that the caller opened it.
  """
  new create(auth: UDPBackendAuth) =>
    """
    Make a backend for the runtime's UDP sockets.
    """
    None

  fun ref bind(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
  =>
    match \exhaustive\ ip_version
    | IP4 =>
      @pony_os_listen_udp4(host.cstring(), port.cstring())
    | IP6 =>
      @pony_os_listen_udp6(host.cstring(), port.cstring())
    | DualStack =>
      @pony_os_listen_udp(host.cstring(), port.cstring())
    end

  fun ref close(fd: U32) =>
    @pony_os_socket_close(fd)

  fun ref recvfrom(event: AsioEventID,
    buffer: Array[U8] iso)
    : (SocketResult, NetAddress iso^, Array[U8] iso^)
  =>
    """
    Read one datagram into `buffer` and return the buffer, truncated to the
    bytes received. Returns `SocketResultError` and an empty buffer when
    `event` is `AsioEvent.none()`.
    """
    _OSRecvfrom(event, consume buffer)

  fun ref sendto(fd: U32,
    data: ByteSeq,
    to: NetAddress box)
    : SocketResult
  =>
    var count: USize = 0
    SocketResultDecoder(
      @pony_os_sendto(fd, data.cpointer(), data.size(), to, addressof count))

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool =>
    @pony_os_sockname(fd, ip)
