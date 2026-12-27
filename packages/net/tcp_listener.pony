class TCPListener[TCP: TCPBackend ref = RuntimeBackend,
  Asio: AsioBackend ref = RuntimeAsio]
  """
  The TCP listener: opens a listening socket, runs the accept loop, and
  enforces the connection limit. A `TCPListenerActor` owns one and delegates to
  it. Create it with `TCPListener(auth, host, port, this)`, using
  `TCPListener.none()` as the field initializer before that.
  """
  // None only in a `none()` placeholder. `create` sets all three.
  var _tcp: (TCP | None) = None
  var _asio: (Asio | None) = None
  var _asio_auth: (AsioBackendAuth | None) = None
  let _host: String
  let _port: String
  let _limit: (MaxSpawn | None)
  let _ip_version: IPVersion
  // The accepted sockets that count for the limit. Empty without a limit.
  var _spawns: _Spawns[TCP, Asio] = _Spawns[TCP, Asio]
  // The number of the actor that checks the spawns, if there is one. The
  // listener must not keep a reference to that actor while its timer runs.
  // `_SpawnChecker` explains why.
  var _checker_number: (U64 | None) = None
  // A checker whose timer failed. It has the connection actors, so the listener
  // keeps it to start it again.
  var _failed_checker: ((_SpawnChecker[TCP, Asio], U64) | None) = None
  var _paused: Bool = false
  var _event: AsioEventID = AsioEvent.none()
  var _fd: U32 = -1
  var _state: _ListenerState = _ListenerNotStarted
  var _enclosing: (TCPListenerActor[TCP, Asio] ref | None)

  new create(auth: TCPListenAuth,
    host: String,
    port: String,
    enclosing: TCPListenerActor[TCP, Asio] ref,
    ip_version: IPVersion = DualStack,
    limit: (MaxSpawn | None) = DefaultMaxSpawn())
  =>
    _tcp = TCP(TCPBackendAuth._derive(auth))
    let asio_auth = AsioBackendAuth._derive(auth)
    _asio = Asio(asio_auth)
    _asio_auth = asio_auth
    _host = host
    _port = port
    _ip_version = ip_version
    _limit = limit
    _enclosing = enclosing
    enclosing._finish_initialization()

  new none() =>
    """
    A placeholder listener for the actor's field before real initialization,
    replaced by a `create` listener once the actor starts.
    """
    _host = ""
    _port = ""
    _limit = None
    _ip_version = DualStack
    _enclosing = None

  fun ref close() =>
    """
    Stop listening. A listener that is closed before it has started never
    listens, and its actor gets no callback for it.
    """
    let was_listening = _is_listening()
    _state = _ListenerClosed
    if not was_listening then
      return
    end

    match \exhaustive\ _enclosing
    | let e: TCPListenerActor[TCP, Asio] ref =>
      _stop_counting()

      if not _event.is_null() then
        _asio_ops().unsubscribe(_event)
        // POSIX closes the listener fd here. On Windows the readiness backend
        // owns the close: it happens when the deferred
        // ProcessSocketNotifications REMOVE from the unsubscribe above is
        // seen, so closing here would strand the disposal handshake. The
        // accepted/rejected fds in _accept are raw (never subscribed), so
        // those closes stay cross-platform.
        ifdef not windows then
          _tcp_ops().close(_fd)
        end
        _fd = -1
        e._on_closed()
      end
    | None =>
      _Unreachable()
    end

  fun _is_listening(): Bool => _state is _ListenerListening

  fun ref local_address(): NetAddress =>
    """
    Return the local IP address. If this TCPListener is closed then the
    address returned is invalid.
    """
    let ip = recover NetAddress end
    // An application can call this on a `none()` placeholder.
    match \exhaustive\ _tcp
    | let tcp: TCP => tcp.sockname(_fd, ip)
    | None => None
    end
    ip

  fun ref _tcp_ops(): TCP =>
    """
    The TCP operations backend for this listener. A `none()` placeholder has no
    backend, and a call on one is a bug in this package.
    """
    match \exhaustive\ _tcp
    | let tcp: TCP => tcp
    | None => _no_tcp()
    end

  fun ref _no_tcp(): TCP =>
    """
    Ends the program.
    """
    _Unreachable()
    // Never runs. Gives the method its return type.
    _no_tcp()

  fun ref _asio_ops(): Asio =>
    """
    The ASIO operations backend for this listener. A `none()` placeholder has
    no backend, and a call on one is a bug in this package.
    """
    match \exhaustive\ _asio
    | let asio: Asio => asio
    | None => _no_asio()
    end

  fun ref _no_asio(): Asio =>
    """
    Ends the program.
    """
    _Unreachable()
    // Never runs. Gives the method its return type.
    _no_asio()

  fun _os_descriptor(): U32 =>
    """
    The socket's OS descriptor.
    """
    _fd

  fun ref _event_notify(event: AsioEventID, flags: U32) =>
    if event isnt _event then
      // The event of a listener that this one replaced.
      if AsioEvent.disposable(flags) then
        _PonyAsio.destroy(event)
      end
      return
    end

    if AsioEvent.errored(flags) then
      close()
      return
    end

    if AsioEvent.readable(flags) then
      _accept()
    end

    if AsioEvent.disposable(flags) then
      _asio_ops().destroy(_event)
      _event = AsioEvent.none()
    end

  fun ref _accept() =>
    match \exhaustive\ _enclosing
    | let e: TCPListenerActor[TCP, Asio] ref =>
      if _is_listening() then
        _restart_checker()

        // _on_accept can close the listener.
        while _is_listening() and not _at_connection_limit() do
          var fd = _tcp_ops().accept(_event)

          // 0: would block, -1: error
          if fd <= 0 then
            return
          end

          try
            let opened = e._on_accept(fd.u32())?
            _count_connection(e, opened, fd.u32())
          else
            // Rejected before an event was created — raw fd, close on both
            // platforms.
            _tcp_ops().close(fd.u32())
          end
        end

        _paused = true
      else
        // It's possible that after closing, we got an event for a connection
        // attempt. If the listener is not open, do not start a new connection.
        return
      end
    | None =>
      _Unreachable()
    end

  fun _at_connection_limit(): Bool =>
    match \exhaustive\ _limit
    | let l: MaxSpawn => _spawns.size() >= l().usize()
    | None => false
    end

  fun ref _count_connection(e: TCPListenerActor[TCP, Asio] ref,
    opened: TCPConnectionActor[TCP, Asio],
    fd: U32)
  =>
    """
    Count an accepted socket for the limit, if there is one. `_on_accept` can
    have closed the listener, and then nothing counts any more.

    An actor that replaces its connection before the connection has closed drops
    the only object that had a reference to the listener. So a checker sends
    `_check_spawn` to the actors of counted connections from time to time. It
    does that below the limit too, because it keeps those actors in memory.
    """
    if (_limit is None) or not _is_listening() then
      opened._register_spawner(e, (0, fd, _spawns.unique_number()))
      return
    end

    opened._register_spawner(e, _spawns.add(opened, fd))
    if _checker_number is None then
      let number = _spawns.unique_number()
      match \exhaustive\ _asio_auth
      | let auth: AsioBackendAuth =>
        _SpawnChecker[TCP, Asio](e, number, _spawns.first_tick(), auth)
      | None =>
        _Unreachable()
      end
      _checker_number = number
    end

  fun ref _checker_ticked(checker: _SpawnChecker[TCP, Asio], number: U64) =>
    """
    Tell a checker what to do now. It stops if nothing counts any more, or if it
    belongs to a listener that this one replaced.
    """
    if not _is_current_checker(number) then
      checker.stop()
    elseif _spawns.size() == 0 then
      _stop_counting()
      checker.stop()
    else
      (let batches, let check, let nsec) = _spawns.tick(_paused)
      checker.answer_tick(batches, check, nsec)
    end

  fun ref _checker_failed(checker: _SpawnChecker[TCP, Asio], number: U64) =>
    """
    Keep a checker whose timer failed. The next `_accept` starts it again. For a
    full listener, that is when another client connects or a counted connection
    closes. Until then, it doesn't accept the clients that already wait.
    """
    if _is_current_checker(number) then
      _failed_checker = (checker, number)
    end

  fun ref _restart_checker() =>
    match _failed_checker = None
    | (let c: _SpawnChecker[TCP, Asio], let number: U64) =>
      _checker_ticked(c, number)
    end

  fun _is_current_checker(number: U64): Bool =>
    match \exhaustive\ _checker_number
    | let current: U64 => current == number
    | None => false
    end

  fun ref _stop_counting() =>
    """
    Forget all the spawns. The current checker stops at its next tick, if it
    hasn't been told to stop already.
    """
    _spawns = _Spawns[TCP, Asio]
    _checker_number = None
    _failed_checker = None

  fun ref _connection_closed(spawn: _Spawn) =>
    """
    Stop counting an accepted socket. Does nothing for a spawn that isn't
    counted: it came twice, this listener has no limit or has closed, or the
    spawn belongs to a listener that this one replaced.
    """
    _spawns.remove(spawn)

    if _paused and not _at_connection_limit() then
      _paused = false
      _accept()
    end

  fun ref _finish_initialization() =>
    // Each new listener sends this message to its actor, so the message can
    // come from a listener that this one replaced. This one can also have
    // closed.
    if _state isnt _ListenerNotStarted then
      return
    end

    match \exhaustive\ _enclosing
    | let e: TCPListenerActor[TCP, Asio] ref =>
      _event = _tcp_ops().listen(_host, _port where ip_version = _ip_version)
      if not _event.is_null() then
        _fd = _asio_ops().event_fd(_event)
        _state = _ListenerListening
        e._on_listening()
      else
        _state = _ListenerClosed
        e._on_listen_failure()
      end
    | None =>
      // The actor replaced its listener with a placeholder.
      None
    end

type _ListenerState is
  (_ListenerNotStarted | _ListenerListening | _ListenerClosed)

primitive _ListenerNotStarted

primitive _ListenerListening

primitive _ListenerClosed
