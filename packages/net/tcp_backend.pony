trait ref TCPBackend
  """
  The TCP operations a connection and listener need from the runtime.
  `RuntimeBackend` is the production implementation; test code can
  substitute a fake to drive the connection state machine without
  real sockets.

  A `TCPListener` or `TCPConnection` makes its own backend: an instance of
  its `TCP` type argument.
  """
  new create(auth: TCPBackendAuth)
    """
    Make a backend. A `TCPListener` or `TCPConnection` passes a
    `TCPBackendAuth` that it makes from the authority it was given. An
    implementation that does not use the runtime's sockets can ignore `auth`.
    """

  fun ref listen(
    host: String,
    port: String,
    ip_version: IPVersion = DualStack)
    : AsioEventID
    """
    Open a listening socket bound to `host`:`port` and subscribe the
    actor that makes the call for accept-readiness events. Returns the
    ASIO event, or a null event on failure.
    """

  fun ref accept(event: AsioEventID): I32
    """
    Accept one pending connection on the listening socket behind
    `event`. Returns the fd (> 0), 0 if none is ready, or -1 on
    error.
    """

  fun ref close(fd: U32)
    """
    Close the socket.
    """

  fun ref connect(
    host: String,
    port: String,
    from: String,
    asio_flags: U32,
    ip_version: IPVersion = DualStack)
    : Array[AsioEventID]
    """
    Start non-blocking TCP connection attempts to `host`:`port`.
    Returns the ASIO events for the attempts started (one per
    resolved address). An empty array means every attempt failed
    immediately.
    """

  fun ref keepalive(fd: U32, secs: U32)
    """
    Enable TCP keepalive on `fd` with an interval of `secs` seconds.
    """

  fun ref peername(fd: U32, ip: NetAddress tag): Bool
    """
    Fill `ip` with the remote address of `fd`. Returns true on
    success.
    """

  fun ref receive(event: AsioEventID,
    buffer: Array[U8] iso,
    offset: USize)
    : (SocketResult, USize, Array[U8] iso^)
    """
    Receive bytes into `buffer`, starting at index `offset`. Returns the
    tri-state socket result, the number of bytes received, and the same array.
    The call is synchronous and non-blocking: `SocketResultRetry` means no
    data was available, `SocketResultError` means an unrecoverable error or
    peer close. If `offset` isn't below `buffer.size()`, returns
    `SocketResultError` without receiving.

    The bytes before `offset` are data the caller hasn't processed yet. Leave
    them, and the array's size, unchanged. On `SocketResultOk` the number of
    bytes received is at least 1 and at most `buffer.size() - offset`.
    `TCPConnection` closes the connection when a receive changes the array's
    size, or reports 0 bytes or more than `buffer.size() - offset` bytes on
    `SocketResultOk`.
    """

  fun ref shutdown(fd: U32)
    """
    Shut down the write side of `fd`.
    """

  fun ref sockname(fd: U32, ip: NetAddress tag): Bool
    """
    Fill `ip` with the local address of `fd`. Returns true on
    success.
    """

  fun ref sendv(event: AsioEventID,
    data: Array[ByteSeq] box,
    from: USize,
    count: USize,
    first_buffer_byte_offset: USize = 0)
    : (SocketResult, USize) ?
    """
    Send `count` buffers from `data` starting at index `from`, skipping the
    first `first_buffer_byte_offset` bytes of `data(from)`.
    Returns the tri-state socket result plus the number of bytes
    sent on `SocketResultOk`. The call is synchronous and
    non-blocking. An implementation must raise an error if
    `first_buffer_byte_offset` is greater than `data(from).size()`, or if
    `data` has fewer than `from + count` entries.
    """

  fun is_socket_connected(fd: U32): Bool
    """
    True when the socket at `fd` has completed a non-blocking connect
    without error.
    """

  fun ref writev_max(): I32
    """
    Maximum number of buffers a single `sendv` call may carry.
    """
