// The runtime reads an asio event only when the calling actor owns it. A
// pointer that is not one of the actor's events gets the same result as
// AsioEvent.none(), and nothing is read or written through it.
//
// The pointer here is to an array's storage, which the program can check
// afterwards. Every element must still be the AsioEvent primitive.
use @pony_exitcode[None](code: I32)
use @pony_asio_event_fd[U32](event: AsioEventID)
use @pony_asio_event_nsec[U64](event: AsioEventID)
use @pony_asio_event_get_disposable[Bool](event: AsioEventID)
use @pony_asio_event_get_readable[Bool](event: AsioEventID)
use @pony_asio_event_get_writeable[Bool](event: AsioEventID)
use @pony_asio_event_set_readable[None](event: AsioEventID, readable: Bool)
use @pony_asio_event_set_writeable[None](event: AsioEventID, writeable: Bool)
use @pony_asio_event_setnsec[None](event: AsioEventID, nsec: U64)
use @pony_asio_event_resubscribe[None](event: AsioEventID)
use @pony_asio_event_resubscribe_read[None](event: AsioEventID)
use @pony_asio_event_resubscribe_write[None](event: AsioEventID)
use @pony_asio_event_unsubscribe[None](event: AsioEventID)
use @pony_asio_event_destroy[None](event: AsioEventID)

actor Main
  new create(env: Env) =>
    let storage = Array[AsioEvent].init(AsioEvent, 16)
    let forged: AsioEventID = storage.cpointer()

    if @pony_asio_event_fd(forged) != -1 then @pony_exitcode(1) end
    if @pony_asio_event_nsec(forged) != 0 then @pony_exitcode(2) end
    if @pony_asio_event_get_disposable(forged) then @pony_exitcode(3) end
    if @pony_asio_event_get_readable(forged) then @pony_exitcode(4) end
    if @pony_asio_event_get_writeable(forged) then @pony_exitcode(5) end

    @pony_asio_event_set_readable(forged, true)
    @pony_asio_event_set_writeable(forged, true)
    @pony_asio_event_setnsec(forged, 1)
    @pony_asio_event_resubscribe(forged)
    @pony_asio_event_resubscribe_read(forged)
    @pony_asio_event_resubscribe_write(forged)
    @pony_asio_event_unsubscribe(forged)
    @pony_asio_event_destroy(forged)

    for element in storage.values() do
      if element isnt AsioEvent then @pony_exitcode(6) end
    end
