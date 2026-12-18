// An actor can send its own _event_notify a message that the runtime did not
// send, with any event ID and flags. The runtime reads nothing through an ID
// in such a message that the actor doesn't own, and the event the actor does
// own still gets its last notification from the runtime.
use @pony_exitcode[None](code: I32)
use @pony_asio_event_create[AsioEventID](
  fd: U32,
  flags: U32,
  nsec: U64,
  noisy: Bool)
use @pony_asio_event_unsubscribe[None](event: AsioEventID)
use @pony_asio_event_destroy[None](event: AsioEventID)

actor Main is AsioEventNotify
  let _storage: Array[AsioEvent] = Array[AsioEvent].init(AsioEvent, 16)
  var _event: AsioEventID = AsioEvent.none()
  var _self_sent: USize = 0

  new create(env: Env) =>
    // Ten seconds, so that the self-sent messages arrive long before it
    // fires.
    _event =
      @pony_asio_event_create(0, AsioEvent.timer(), 10_000_000_000, true)

    if _event.is_null() then
      @pony_exitcode(1)
      return
    end

    // The exit code stays 2 unless the runtime's last notification arrives.
    @pony_exitcode(2)

    // Flags of 0 are the flags of an event's last notification.
    _event_notify(AsioEvent.none(), 0, 0)
    _event_notify(_storage.cpointer(), 0, 0)
    _event_notify(_event, 0, 0)

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if _self_sent < 3 then
      _self_sent = _self_sent + 1

      if _self_sent == 3 then
        for element in _storage.values() do
          if element isnt AsioEvent then
            @pony_exitcode(3)
            return
          end
        end

        @pony_asio_event_unsubscribe(_event)
      end

      return
    end

    if (event is _event) and AsioEvent.disposable(flags) then
      @pony_asio_event_destroy(event)
      @pony_exitcode(0)
    else
      @pony_exitcode(4)
    end
