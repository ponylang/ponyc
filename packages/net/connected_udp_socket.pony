class ConnectedUDPSocket[
  UDP: ConnectedUDPBackend ref = ConnectedUDPRuntimeBackend]
  """
  A UDP socket connected to a single peer: bind, connect, send datagrams,
  receive datagrams, and close. The peer is fixed at creation and the kernel
  filters incoming datagrams by source address.

  A `ConnectedUDPSocketActor` owns one and delegates to it.

  Create with
  `ConnectedUDPSocket(auth, host, port, peer_host, peer_port, enclosing, ler)`,
  using `ConnectedUDPSocket.none()` as the field initializer before that.
  See the package documentation for the full lifecycle.
  """
  // None only in a `none()` placeholder. `create` sets it.
  var _udp: (UDP | None) = None
  var _state: _ConnectedUDPSocketState[UDP] ref = _ConnectedUDPNone[UDP]
  var _event: AsioEventID = AsioEvent.none()
  var _fd: U32 = -1
  let _host: String
  let _port: String
  let _peer_host: String
  let _peer_port: String
  let _ip_version: IPVersion
  let _read_buffer_size: USize
  let _max_datagrams_per_turn: USize
  var _enclosing: (ConnectedUDPSocketActor[UDP] ref | None)
  var _ler: (ConnectedUDPLifecycleEventReceiver[UDP] ref | None)

  new create(auth: UDPAuth,
    host: String,
    port: String,
    peer_host: String,
    peer_port: String,
    enclosing: ConnectedUDPSocketActor[UDP] ref,
    ler: ConnectedUDPLifecycleEventReceiver[UDP] ref,
    read_buffer_size: ReadBufferSize = DefaultReadBufferSize(),
    ip_version: IPVersion = DualStack,
    max_datagrams_per_turn: USize = 256)
  =>
    """
    Bind a UDP socket to `host`:`port` and connect it to
    `peer_host`:`peer_port`. Port `"0"` for the local side lets the OS
    assign an ephemeral port.
    """
    _udp = UDP(UDPBackendAuth(auth))
    _host = host
    _port = port
    _peer_host = peer_host
    _peer_port = peer_port
    _ip_version = ip_version
    _read_buffer_size = read_buffer_size()
    _max_datagrams_per_turn = max_datagrams_per_turn
    _enclosing = enclosing
    _ler = ler

    enclosing._finish_initialization()

  new none() =>
    """
    Placeholder for field initialization before the real constructor runs.
    """
    _host = ""
    _port = ""
    _peer_host = ""
    _peer_port = ""
    _ip_version = DualStack
    _read_buffer_size = 16384
    _max_datagrams_per_turn = 256
    _enclosing = None
    _ler = None

  fun ref send(data: ByteSeq): UDPSendResult =>
    """
    Send one datagram to the connected peer. Returns `UDPSendOk` when the
    datagram was handed to the OS. UDP sends are synchronous and
    all-or-nothing: the entire datagram goes out or nothing does.
    """
    _state.send(this, data)

  fun ref close() =>
    """
    Close the socket. No graceful shutdown: the fd is closed immediately.
    """
    _state.close(this)

  fun ref local_address(): NetAddress =>
    """
    Return the local IP address the socket is bound to.
    """
    let ip = recover NetAddress end
    // An application can call this on a `none()` placeholder.
    match \exhaustive\ _udp
    | let udp: UDP => udp.sockname(_fd, ip)
    | None => None
    end
    ip

  fun ref remote_address(): NetAddress =>
    """
    Return the remote peer address the socket is connected to.
    """
    let ip = recover NetAddress end
    // An application can call this on a `none()` placeholder.
    match \exhaustive\ _udp
    | let udp: UDP => udp.peername(_fd, ip)
    | None => None
    end
    ip

  fun ref _udp_ops(): UDP =>
    """
    The UDP operations backend for this socket. A `none()` placeholder has no
    backend, and a call on one is a bug in this package.
    """
    match \exhaustive\ _udp
    | let udp: UDP => udp
    | None => _no_udp()
    end

  fun ref _no_udp(): UDP =>
    """
    Ends the program.
    """
    _Unreachable()
    // Never runs. Gives the method its return type.
    _no_udp()

  fun ref read_again() =>
    """
    Re-enter the read loop. Called internally after yielding or exhausting the
    per-turn budget; applications do not call this directly.
    """
    _state.read_again(this)

  fun is_open(): Bool =>
    """
    True when the socket is connected and has not been closed.
    """
    _state.is_open()

  fun is_closed(): Bool =>
    """
    True when the socket has been closed.
    """
    _state.is_closed()

  fun get_so_rcvbuf(): (U32, U32) =>
    """
    Get the OS receive buffer size for this socket.
    Returns (errno, value). On success errno is 0.
    """
    getsockopt_u32(OSSockOpt.sol_socket(), OSSockOpt.so_rcvbuf())

  fun set_so_rcvbuf(bufsize: U32): U32 =>
    """
    Set the OS receive buffer size for this socket.
    Returns 0 on success, or a non-zero errno.
    """
    setsockopt_u32(OSSockOpt.sol_socket(), OSSockOpt.so_rcvbuf(), bufsize)

  fun get_so_sndbuf(): (U32, U32) =>
    """
    Get the OS send buffer size for this socket.
    Returns (errno, value). On success errno is 0.
    """
    getsockopt_u32(OSSockOpt.sol_socket(), OSSockOpt.so_sndbuf())

  fun set_so_sndbuf(bufsize: U32): U32 =>
    """
    Set the OS send buffer size for this socket.
    Returns 0 on success, or a non-zero errno.
    """
    setsockopt_u32(OSSockOpt.sol_socket(), OSSockOpt.so_sndbuf(), bufsize)

  fun getsockopt(level: I32,
    option_name: I32,
    option_max_size: USize = 4)
    : (U32, Array[U8] iso^)
  =>
    """
    General interface to `getsockopt(2)`. Returns `(0, data)` on success or
    `(errno, undefined)` on failure. Returns `(1, empty)` when the socket is
    not open.
    """
    _state.getsockopt(this, level, option_name, option_max_size)

  fun getsockopt_u32(level: I32, option_name: I32): (U32, U32) =>
    """
    Wrapper for `getsockopt(2)` where the kernel returns a C `uint32_t`.
    Returns `(0, value)` on success or `(errno, undefined)` on failure.
    Returns `(1, 0)` when the socket is not open.
    """
    _state.getsockopt_u32(this, level, option_name)

  fun setsockopt(level: I32,
    option_name: I32,
    option: Array[U8])
    : U32
  =>
    """
    General interface to `setsockopt(2)`. Returns 0 on success, or a non-zero
    errno. Returns non-zero when the socket is not open.
    """
    _state.setsockopt(this, level, option_name, option)

  fun setsockopt_u32(level: I32, option_name: I32, option: U32): U32 =>
    """
    Wrapper for `setsockopt(2)` where the kernel expects a C `uint32_t`.
    Returns 0 on success, or a non-zero errno. Returns non-zero when the
    socket is not open.
    """
    _state.setsockopt_u32(this, level, option_name, option)

  fun ref _set_state(state: _ConnectedUDPSocketState[UDP] ref) =>
    _state = state

  fun ref _dispatch_io_event(flags: U32) =>
    if AsioEvent.errored(flags) then
      _do_close()
      return
    end

    if AsioEvent.readable(flags) then
      _pending_reads()
    end

  fun ref _pending_reads() =>
    match \exhaustive\ _ler
    | let ler: ConnectedUDPLifecycleEventReceiver[UDP] ref =>
      var total_bytes_read: USize = 0
      var datagrams_read: USize = 0

      while true do
        if _state.is_closed() then
          return
        end

        if total_bytes_read >= _read_buffer_size then
          _queue_read()
          return
        end

        if datagrams_read >= _max_datagrams_per_turn then
          _queue_read()
          return
        end

        (let result, _, let buffer) =
          _udp_ops().recvfrom(
            _event,
            recover Array[U8] .> undefined(_read_buffer_size) end)

        match \exhaustive\ result
        | SocketResultOk =>
          let count = buffer.size()
          total_bytes_read = total_bytes_read + count
          datagrams_read = datagrams_read + 1
          match \exhaustive\ ler._on_received(consume buffer)
          | KeepReading => None
          | YieldReading =>
            _queue_read()
            return
          end
        | SocketResultRetry =>
          return
        | SocketResultError =>
          _queue_read()
          return
        end
      end
    | None =>
      _Unreachable()
    end

  fun ref _do_send(data: ByteSeq): UDPSendResult =>
    match \exhaustive\ _udp_ops().send(_fd, data)
    | SocketResultOk => UDPSendOk
    | SocketResultRetry => UDPSendWouldBlock
    | SocketResultError => UDPSendError
    end

  fun ref _do_close() =>
    _PonyAsio.unsubscribe(_event)
    ifdef not windows then
      _udp_ops().close(_fd)
      _fd = -1
    end
    _state = _ConnectedUDPClosed[UDP]
    match \exhaustive\ _ler
    | let ler: ConnectedUDPLifecycleEventReceiver[UDP] ref =>
      ler._on_closed()
    | None =>
      _Unreachable()
    end

  fun ref _do_read_again() =>
    _pending_reads()

  fun ref _queue_read() =>
    match \exhaustive\ _enclosing
    | let e: ConnectedUDPSocketActor[UDP] ref =>
      e._read_again()
    | None =>
      _Unreachable()
    end

  fun ref _event_notify(event: AsioEventID, flags: U32) =>
    if event isnt _event then
      if AsioEvent.disposable(flags) then
        _PonyAsio.destroy(event)
      end
      return
    end

    _state.event_notify(this, flags)

    if AsioEvent.disposable(flags) then
      _PonyAsio.destroy(event)
      _event = AsioEvent.none()
    end

  fun ref _finish_initialization() =>
    // Each new socket sends this message to its actor, so the message can come
    // from a socket that this one replaced. This one can also have closed.
    match _state
    | let _: _ConnectedUDPNone[UDP] => None
    else
      return
    end

    match \exhaustive\ _ler
    | let ler: ConnectedUDPLifecycleEventReceiver[UDP] ref =>
      _event = _udp_ops().bind(_host, _port where ip_version = _ip_version)

      if not _event.is_null() then
        _fd = _PonyAsio.event_fd(_event)

        if _udp_ops().connect(
          _fd, _peer_host, _peer_port where ip_version = _ip_version)
        then
          _state = _ConnectedUDPOpen[UDP]
          ler._on_connected()
        else
          _PonyAsio.unsubscribe(_event)
          ifdef not windows then
            _udp_ops().close(_fd)
            _fd = -1
          end
          _state = _ConnectedUDPClosed[UDP]
          ler._on_connect_failure()
        end
      else
        _state = _ConnectedUDPClosed[UDP]
        ler._on_bind_failure()
      end
    | None =>
      // The actor replaced its socket with a placeholder.
      None
    end

  fun _do_getsockopt(level: I32,
    option_name: I32,
    option_max_size: USize)
    : (U32, Array[U8] iso^)
  =>
    _OSSocket.getsockopt(_fd, level, option_name, option_max_size)

  fun _do_getsockopt_u32(level: I32, option_name: I32): (U32, U32) =>
    _OSSocket.getsockopt_u32(_fd, level, option_name)

  fun _do_setsockopt(level: I32,
    option_name: I32,
    option: Array[U8])
    : U32
  =>
    _OSSocket.setsockopt(_fd, level, option_name, option)

  fun _do_setsockopt_u32(level: I32, option_name: I32, option: U32): U32 =>
    _OSSocket.setsockopt_u32(_fd, level, option_name, option)
