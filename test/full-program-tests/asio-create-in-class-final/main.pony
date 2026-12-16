// A class's finaliser runs in the actor that allocated the object, while that
// actor collects garbage. An asio event created there belongs to that actor:
// the actor gets the event's notifications and can unsubscribe and destroy it.
//
// Main allocates objects whose finalisers each start a timer, and enough
// other memory to make it collect them. Each timer keeps the program running
// until Main has destroyed it, so the program ends only when every timer has
// gone through unsubscribe, the last notification, and destroy. The exit code
// is 0 once one of them has.
use @pony_exitcode[None](code: I32)
use @pony_asio_event_create[AsioEventID](
  fd: U32,
  flags: U32,
  nsec: U64,
  noisy: Bool)
use @pony_asio_event_unsubscribe[None](event: AsioEventID)
use @pony_asio_event_destroy[None](event: AsioEventID)

class _Garbage
  fun _final() =>
    @pony_asio_event_create(0, AsioEvent.timer(), 1_000_000, true)

actor Main is AsioEventNotify
  var _rounds: USize = 0

  new create(env: Env) =>
    @pony_exitcode(1)
    churn()

  be churn() =>
    var i: USize = 0
    while i < 100 do
      _Garbage
      Array[U8].init(0, 4096)
      i = i + 1
    end

    _rounds = _rounds + 1
    if _rounds < 20 then churn() end

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) =>
    if AsioEvent.disposable(flags) then
      @pony_asio_event_destroy(event)
      @pony_exitcode(0)
    else
      @pony_asio_event_unsubscribe(event)
    end
