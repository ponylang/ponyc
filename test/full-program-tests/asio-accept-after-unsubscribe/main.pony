use @pony_os_listen_tcp4[AsioEventID](host: Pointer[U8] tag,
  service: Pointer[U8] tag)
use @pony_os_accept[I32](event: AsioEventID)
use @pony_os_socket_close[None](fd: I32)
use @pony_asio_event_fd[I32](event: AsioEventID)
use @pony_asio_event_unsubscribe[None](event: AsioEventID)
use @pony_asio_event_destroy[None](event: AsioEventID)
use @pony_exitcode[None](code: I32)

// After an actor unsubscribes an event, it can close the socket, and then the
// system can give the socket's descriptor to another socket. So an accept on
// the event must not use the descriptor any more. Here, the socket is still
// open and no connection is waiting, so an accept that uses it returns 0. The
// exit code is 1 if every check passes. Otherwise, it's the number of the
// failed check.
actor Main
  new create(env: Env) =>
    let event = @pony_os_listen_tcp4("127.0.0.1".cstring(), "0".cstring())
    if event.is_null() then
      @pony_exitcode(2)
      return
    end

    let before = @pony_os_accept(event)
    @pony_asio_event_unsubscribe(event)
    let after = @pony_os_accept(event)

    // On Windows, the runtime closes the socket.
    ifdef not windows then
      @pony_os_socket_close(@pony_asio_event_fd(event))
    end

    @pony_exitcode(
      if before != 0 then 3 elseif after != -1 then 4 else 1 end)

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if AsioEvent.disposable(flags) then
      @pony_asio_event_destroy(event)
    end
