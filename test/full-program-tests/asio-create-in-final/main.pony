// An actor that is being destroyed can't create an asio event: it would be
// freed before a notification could reach it. Creation gives AsioEvent.none().
//
// Main creates actors that nothing refers to, then keeps allocating so that
// the runtime collects them while the program is still running. Each one
// tries to start a timer in its finaliser.
use @pony_exitcode[None](code: I32)
use @pony_asio_event_create[AsioEventID](
  fd: U32,
  flags: U32,
  nsec: U64,
  noisy: Bool)

actor _Dying is AsioEventNotify
  new create() => None

  be _event_notify(event: AsioEventID, flags: U32, arg: U32) => None

  fun _final() =>
    let event =
      @pony_asio_event_create(0, AsioEvent.timer(), 50_000_000, false)

    if not event.is_null() then @pony_exitcode(1) end

actor Main
  new create(env: Env) =>
    var i: USize = 0
    while i < 2000 do
      _Dying
      i = i + 1
    end

    churn(0)

  be churn(n: USize) =>
    let garbage = Array[Array[U8]]
    var i: USize = 0
    while i < 200 do
      garbage.push(Array[U8].init(0, 4096))
      i = i + 1
    end

    if n < 3000 then churn(n + 1) end
