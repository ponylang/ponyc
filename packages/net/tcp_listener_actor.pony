trait tag TCPListenerActor[TCP: TCPBackend ref = RuntimeBackend,
  Asio: AsioBackend ref = RuntimeAsio]
  is AsioEventNotify
  """
  The actor trait a listener actor implements. Provide `_listener()` returning
  the `TCPListener` the actor owns; the behaviors here deliver ASIO events to
  it. Implement `_on_accept` to build a connection actor for each accepted
  socket, and the listen lifecycle callbacks (`_on_listening`,
  `_on_listen_failure`, `_on_closed`) as needed.
  """
  fun ref _listener(): TCPListener[TCP, Asio]

  fun ref _on_accept(fd: U32): TCPConnectionActor[TCP, Asio] ?
    """
    Called when a connection is accepted. Return the actor that has the server
    connection for `fd`. The actor should create that connection in its
    constructor. If it creates the connection later, a listener with a `limit`
    can stop counting the connection, and then accept more than the limit
    allows.
    """

  fun ref _on_closed() =>
    """
    Called after the listener stops listening. Not called for a listener that
    is closed before it has started.
    """
    None

  fun ref _on_listen_failure() =>
    """
    Called if we are unable to open the listener
    """
    None

  fun ref _on_listening() =>
    """
    Called once the listener is ready to accept connections
    """
    None

  be dispose() =>
    """
    Stop listening
    """
    _listener().close()

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    // `arg` is part of the runtime AsioEventNotify interface; the listener
    // does not use it (it carried the IOCP accept fd under the old backend).
    _listener()._event_notify(event, flags)

  be _connection_closed(spawn: _Spawn) =>
    """
    A connection that the listener accepted has closed, or its actor doesn't
    have it.
    """
    _listener()._connection_closed(spawn)

  be _spawn_checker_ticked(checker: _SpawnChecker[TCP, Asio], number: U64) =>
    _listener()._checker_ticked(checker, number)

  be _spawn_checker_failed(checker: _SpawnChecker[TCP, Asio], number: U64) =>
    _listener()._checker_failed(checker, number)

  be _finish_initialization() =>
    _listener()._finish_initialization()
