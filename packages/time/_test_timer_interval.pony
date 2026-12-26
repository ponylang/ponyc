use "pony_test"

class \nodoc\ iso _TestTimerInterval is UnitTest
  """
  After many intervals, a timer has counted as many as have passed, whatever its
  slop is.
  """
  fun name(): String => "time/Timer.interval"

  fun apply(h: TestHelper) =>
    for slop in [as USize: 0; 10; 20; 24].values() do
      for interval in
        [ as U64:
          1; 1_000; 500_000; 1_048_576; 2_000_000; 10_000_000; 1_000_000_000
        ].values()
      do
        _check(h, slop, interval)
      end
    end

  fun _check(h: TestHelper, slop: USize, interval: U64) =>
    let case: String =
      "slop " + slop.string() + ", interval " + interval.string()
    let notify: _TestTimerCount ref = _TestTimerCount
    let timer = Timer.abs(notify, Time.now(), interval)
    let first = timer._next()
    timer._slop(slop)

    var fires: USize = 0
    while fires < 1_000 do
      let current = timer._next()
      h.assert_true(timer._fire(current), case + ": stays scheduled")
      if timer._next() <= current then
        h.fail(case + ": the next expiration isn't later")
        return
      end
      fires = fires + 1
    end

    h.assert_eq[U64](
      (first + (notify.count * interval)) >> slop.u64(),
      timer._next(),
      case)

class \nodoc\ iso _TestTimerIntervalHuge is UnitTest
  """
  A timer with an interval of centuries doesn't fire again soon.
  """
  fun name(): String => "time/Timer.interval/huge"

  fun apply(h: TestHelper) =>
    for slop in [as USize: 0; 1; 20].values() do
      for interval in
        [as U64: 1 << 62; (1 << 63) - 1; 1 << 63; U64.max_value()].values()
      do
        let timer = Timer(_TestTimerCount, 0, interval)
        timer._slop(slop)
        let current = timer._next()
        timer._fire(current)
        h.assert_true(
          (timer._next() - current).i64() >= ((I64(1) << 62) >> slop.u64()),
          "slop " + slop.string() + ", interval " + interval.string())
      end
    end
