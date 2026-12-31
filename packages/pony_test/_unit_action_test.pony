primitive \nodoc\ _UnitActionTests is TestList
  fun tag tests(test: PonyTest) =>
    let both: Array[String] val = ["visit A"; "visit B"]
    let empty: Array[String] val = recover val Array[String] end
    let late: Array[String] val =
      [ "Test timed out without completing"
        "Action never completed:"
        "Action never completed: late"
        "timer fired"]
    test(
      _CheckSampleRun(
        "unit_action_pending",
        _UnitPending,
        ["visit A"; "visit A"],
        [ "samples finished (2/2)"
          "Test timed out without completing"
          "Action never completed: unit"
          "timer fired"]))
    let hold: Array[String] val =
      [ "Test timed out without completing"
        "Complete(true) called"
        "Action completed: unit"
        "never completed:"
        "Property action never completed: hold"
        "timer fired"]
    test(_CheckSampleRun("unit_action_waived", _UnitWaived, ["visit A"], hold))
    test(
      _CheckSampleRun(
        "unit_action_waived_property_timer",
        _UnitWaivedPropertyTimer,
        ["visit A"],
        hold))
    test(
      _CheckSampleRun(
        "unit_action_late_failure",
        _UnitLateFailure,
        ["visit A"],
        ["Action failed: unit"]))
    test(_CheckSampleRun("unit_action_replaced", _UnitReplaced, both, late))
    test(_CheckSampleRun("unit_action_late", _UnitLate, both))
    test(_CheckSampleRun("unit_action_explicit", _UnitExplicit, both))
    test(_CheckSampleRun("unit_action_done", _UnitDone, both))
    test(
      _CheckSampleRun(
        "unit_action_failure",
        _UnitFailed,
        ["visit A"],
        ["Property failed for sample 42"]))
    test(_CheckSampleRun("unit_action_only", _UnitOnly, empty))
    test(_CheckSampleRun("unit_action_next", _UnitNext, empty, late))
    test(
      _CheckSampleRun(
        "unit_action_property_timer",
        _OnlyPropertyTimer,
        ["visit A"]))

primitive \nodoc\ _UnitPending is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitPending))

primitive \nodoc\ _UnitReplaced is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitReplaced))

primitive \nodoc\ _UnitLateFailure is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitLateFailure))

primitive \nodoc\ _UnitLate is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitLate))

primitive \nodoc\ _UnitExplicit is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitExplicit))

primitive \nodoc\ _UnitDone is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitDone))

primitive \nodoc\ _UnitFailed is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitFailed))

primitive \nodoc\ _UnitOnly is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitOnly))

primitive \nodoc\ _UnitNext is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitNext))

primitive \nodoc\ _OnlyPropertyTimer is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_OnlyPropertyTimer))

primitive \nodoc\ _UnitWaived is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitWaived))

primitive \nodoc\ _UnitWaivedPropertyTimer is TestList
  fun tag tests(test: PonyTest) => test(_UnitAction(_UnitWaivedPropertyTimer))

type _UnitActionCase is
  ( _UnitPending | _UnitReplaced | _UnitLate | _UnitExplicit | _UnitDone
  | _UnitFailed | _UnitOnly | _UnitNext | _OnlyPropertyTimer
  | _UnitWaived | _UnitWaivedPropertyTimer | _UnitLateFailure )

class \nodoc\ iso _UnitAction is UnitTest
  let _case: _UnitActionCase

  new iso create(which: _UnitActionCase) => _case = which

  fun name(): String => "unit"

  fun timed_out(h: TestHelper) => h.log("timer fired")

  fun apply(h: TestHelper) ? =>
    let which = _case
    if (which isnt _OnlyPropertyTimer) and
      (which isnt _UnitWaivedPropertyTimer)
    then
      h.long_test(500_000_000)
    end
    h.expect_action("unit")
    if (which is _UnitOnly) or (which is _UnitNext) then
      h.complete_action("unit")
      if which is _UnitNext then h.expect_action("late") end
      return
    end

    let samples: USize = if which is _UnitPending then 2 else 1 end
    let params = PropertyParams(samples, 42, 0 where regression_db' = false)
    let gen = recover val Generators.unit[U8](42) end
    h.for_all[U8](gen, params)({(x, ph) =>
      ph.log("visit A")
      match \exhaustive\ which
      | _UnitPending => ph.classify("samples finished")
      | _UnitReplaced =>
        h.complete_action("unit")
        h.expect_action("late")
      | _UnitExplicit | _UnitLate =>
        h.expect_action("second")
        h.complete(true)
      | _UnitLateFailure =>
        h.complete(true)
        h.fail_action("unit")
      | _UnitDone => h.complete_action("unit")
      | _UnitFailed => ph.complete(false)
      | _UnitWaived | _UnitWaivedPropertyTimer =>
        if which is _UnitWaivedPropertyTimer then ph.long_test(500_000_000) end
        ph.expect_action("hold")
      | _OnlyPropertyTimer => ph.long_test(500_000_000)
      | _UnitOnly | _UnitNext => h.fail("Unexpected property call")
      end
    })?
    if (which is _UnitWaived) or (which is _UnitWaivedPropertyTimer) then
      h.complete(true)
      h.complete_action("unit")
      h.expect_action("late")
      return
    end
    if (which is _UnitPending) or (which is _OnlyPropertyTimer) then return end

    h.for_all[U8](gen, params)({(x, ph) =>
      ph.log("visit B")
      if which is _UnitLate then h.expect_action("late") end
      ph.complete(true)
    })?
