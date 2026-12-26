use "pony_test"

class \nodoc\ iso _TestTimerFire is UnitTest
  """
  A timer stays scheduled until it fires. After that, only a timer with an
  interval does, unless its notifier returns false.
  """
  fun name(): String => "time/Timer.fire"

  fun apply(h: TestHelper) =>
    // (interval, what the notifier returns, ticks after the expiration,
    // whether it fires, whether it stays scheduled)
    for (interval, again, late, fires, stays) in
      [ as (U64, Bool, U64, Bool, Bool):
        (0, true, -1, false, true)
        (0, true, 0, true, false)
        (0, true, 1, true, false)
        (0, false, 0, true, false)
        (100, true, -1, false, true)
        (100, true, 0, true, true)
        (100, true, 1, true, true)
        (100, false, 0, true, false)
      ].values()
    do
      let notify = _TestTimerFireNotify(again)
      let timer = Timer.abs(notify, Time.now(), interval)
      let case = "interval " + interval.string() + ", again " +
        again.string() + ", late " + late.i64().string()
      let scheduled = timer._fire(timer._next() + late)
      h.assert_eq[Bool](fires, notify.fired == 1, case + ": fires")
      h.assert_eq[Bool](stays, scheduled, case + ": stays scheduled")
      h.assert_eq[Bool](not again, notify.cancelled == 1, case + ": cancelled")
    end

class \nodoc\ _TestTimerFireNotify is TimerNotify
  let _again: Bool
  var fired: USize = 0
  var cancelled: USize = 0

  new create(again: Bool) =>
    _again = again

  fun ref apply(timer: Timer, count: U64): Bool =>
    fired = fired + 1
    _again

  fun ref cancel(timer: Timer) =>
    cancelled = cancelled + 1
