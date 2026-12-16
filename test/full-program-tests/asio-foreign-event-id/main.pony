// An actor can use only the asio events it created. Another actor that gets
// hold of the event's ID can't unsubscribe it.
//
// _Owner starts a timer far in the future and gives its ID to _Other, which
// tries to unsubscribe it. _Owner then sets the timer to fire at once. The
// timer fires only if the unsubscribe did nothing. A disposable notification
// before the timer fires means the unsubscribe took effect.
use @pony_exitcode[None](code: I32)
use @pony_asio_event_create[AsioEventID](
  fd: U32,
  flags: U32,
  nsec: U64,
  noisy: Bool)
use @pony_asio_event_setnsec[None](event: AsioEventID, nsec: U64)
use @pony_asio_event_unsubscribe[None](event: AsioEventID)
use @pony_asio_event_destroy[None](event: AsioEventID)

actor _Other
  be unsubscribe(owner: _Owner, event: AsioEventID) =>
    @pony_asio_event_unsubscribe(event)
    owner.tried()

actor _Owner is AsioEventNotify
  var _event: AsioEventID = AsioEvent.none()
  var _fired: Bool = false

  new create() =>
    // Ten seconds, so that _Other runs long before it fires.
    _event =
      @pony_asio_event_create(0, AsioEvent.timer(), 10_000_000_000, true)

    if _event.is_null() then
      @pony_exitcode(1)
    else
      _Other.unsubscribe(this, _event)
    end

  be tried() =>
    @pony_asio_event_setnsec(_event, 1_000_000)

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if event isnt _event then
      @pony_exitcode(2)
    elseif AsioEvent.disposable(flags) then
      if not _fired then @pony_exitcode(3) end
      @pony_asio_event_destroy(event)
      _event = AsioEvent.none()
    elseif not _fired then
      _fired = true
      @pony_asio_event_unsubscribe(event)
    end

actor Main
  new create(env: Env) =>
    _Owner
