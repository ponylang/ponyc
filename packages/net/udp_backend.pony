trait ref UDPBackend
  """
  The UDP operations a socket needs from the runtime. `UDPRuntimeBackend` is
  the production implementation; test code can substitute a fake to drive the
  socket state machine without real sockets.

  A `UDPSocket` makes its own backend: an instance of its `UDP` type
  argument.
  """
  new create(auth: UDPBackendAuth)
    """
    Make a backend. A `UDPSocket` passes a `UDPBackendAuth` that it makes from
    the `UDPAuth` it was given. An implementation that does not use the
    runtime's sockets can ignore `auth`.
    """

  fun ref bind(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
    """
    Bind a UDP socket to `host`:`port` and subscribe the actor that makes
    the call for readiness events. Returns the ASIO event, or a null event on
    failure.
    """

  fun ref close(fd: U32)
    """
    Close the socket.
    """

  fun ref recvfrom(event: AsioEventID,
    buffer: Array[U8] iso)
    : (SocketResult, NetAddress iso^, Array[U8] iso^)
    """
    Receive one datagram into `buffer`. Writes at most `buffer.size()` bytes;
    the rest of a longer datagram is lost. Returns the tri-state socket
    result, the sender address, and the same array. On `SocketResultOk` the
    array must be truncated to the bytes received, because the caller takes
    the datagram's length from the array's size.
    """

  fun ref sendto(fd: U32,
    data: ByteSeq,
    to: NetAddress box)
    : SocketResult
    """
    Send one datagram. Returns `SocketResultOk` on success,
    `SocketResultRetry` when the OS buffer is full, or `SocketResultError`
    on failure. No byte count: POSIX datagram `sendto` is all-or-nothing.
    """

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool
    """
    Fill `ip` with the local address of `fd`. Returns true on success.
    """
