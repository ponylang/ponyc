use "pony_test"

class \nodoc\ iso _TestTimerExpiration is UnitTest
  """
  A timer for a time in the past is due now, however long ago that is. A timer
  for a time in the future isn't, however far away that is.
  """
  fun name(): String => "time/Timer.expiration"

  fun apply(h: TestHelper) =>
    (let sec, let nsec) = Time.now()
    let year: I64 = 31_536_000

    for slop in [as USize: 0; 1; 20].values() do
      let abs = this~_abs(h, slop)
      abs("now", sec, nsec, true)
      abs("ten seconds ago", sec - 10, nsec, true)
      abs("50 years ago", sec - (50 * year), nsec, true)
      abs("300 years ago", sec - (300 * year), nsec, true)
      abs("600 years ago", sec - (600 * year), nsec, true)
      abs("the epoch", 0, 0, true)
      abs("the first second", I64.min_value(), 0, true)
      abs("in a minute", sec + 60, nsec, false)
      abs("in 100 years", sec + (100 * year), nsec, false)
      abs("in 600 years", sec + (600 * year), nsec, false)
      abs("the last second", I64.max_value(), 0, false)

      let relative = this~_relative(h, slop)
      relative("0 from now", 0, true)
      relative("a minute from now", 60_000_000_000, false)
      relative("2^63 from now", 1 << 63, false)
      relative("2^64 - 1 from now", U64.max_value(), false)
    end

  fun _abs(
    h: TestHelper,
    slop: USize,
    case: String,
    sec: I64,
    nsec: I64,
    due: Bool)
  =>
    let notify: _TestTimerCount ref = _TestTimerCount
    _check(h, slop, case, Timer.abs(notify, (sec, nsec)), due)
    h.assert_eq[Bool](
      due,
      notify.count == 1,
      case + ": notified, slop " + slop.string())

  fun _relative(
    h: TestHelper,
    slop: USize,
    case: String,
    nsec: U64,
    due: Bool)
  =>
    _check(h, slop, case, Timer(_TestTimerCount, nsec), due)

  fun _check(
    h: TestHelper,
    slop: USize,
    case: String,
    timer: Timer,
    due: Bool)
  =>
    timer._slop(slop)
    let current = Time.nanos() >> slop.u64()
    // An expiration that is over is behind the current time, modulo 2^64.
    h.assert_eq[Bool](
      due,
      (current - timer._next()) < (1 << 63),
      case + ", slop " + slop.string())
    timer._fire(current)

class \nodoc\ iso _TestTimerExpirationKeepsPhase is UnitTest
  """
  A timer with an interval and an expiration before the clock started fires
  once, with the number of intervals that are over. The next expiration is a
  whole number of intervals after the first.
  """
  fun name(): String => "time/Timer.expiration/keeps_phase"

  fun apply(h: TestHelper) =>
    let notify: _TestTimerCount ref = _TestTimerCount
    let interval: U64 = 1_000
    let timer = Timer.abs(notify, (0, 0), interval << 20)
    timer._slop(20)
    // The epoch on the clock of the timer.
    (let sec, let nsec) = Time.now()
    let epoch = (Time.nanos().i64() - ((sec * 1_000_000_000) + nsec)) >> 20
    let current = Time.nanos() >> 20

    h.assert_true(timer._fire(current))
    let expected = ((current - epoch.u64()) / interval) + 1
    h.assert_true(
      (notify.count >= (expected - 1)) and (notify.count <= (expected + 1)),
      notify.count.string() + " isn't about " + expected.string())
    // Two reads of the clocks can be a little apart.
    let drift =
      (timer._next().i64() - (epoch + (notify.count * interval).i64())).abs()
    h.assert_true(drift <= 100, "off by " + drift.string())

class \nodoc\ _TestTimerCount is TimerNotify
  var count: U64 = 0

  fun ref apply(timer: Timer, count': U64): Bool =>
    count = count + count'
    true
