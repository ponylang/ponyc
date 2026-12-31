primitive \nodoc\ _RejectedSampleTests is TestList
  fun tag tests(test: PonyTest) =>
    test(
      _CheckSampleRun(
        "reject_earlier_step",
        _RejectEarlierStep,
        ["visit invariant"; "visit rejected"; "visit retry"]))
    let both: Array[String] val = ["visit rejected"; "visit retry"]
    test(
      _CheckSampleRun(
        "reject_completion",
        _RejectCompletion,
        both,
        [ "Long test, timeout 500000000"
          "Test timed out without completing"
          "Property action never completed: pending"]))
    test(_CheckSampleRun("reject_pending", _RejectPending, both))
    test(_CheckSampleRun("reject_last", _RejectLast, ["visit rejected"]))
    test(
      _CheckSampleRun(
        "reject_limit",
        _RejectLimit,
        ["visit rejected"],
        ["Unable to generate valid commands, 1 consecutive samples rejected"],
        "target() called with NaN score"))
    test(
      _CheckSampleRun(
        "reject_after_abort",
        _RejectAfterAbort,
        ["visit rejected"],
        ["Complete(false) called"],
        "discarded assertion"))
    test(
      _CheckSampleRun(
        "reject_then_fail",
        _RejectThenFail,
        both,
        ["retry failure"; "attempt (1/1)"; "command (1/1)"]))
    test(
      _CheckSampleRun(
        "reject_reset",
        _RejectReset,
        ["visit rejected"; "visit retry"; "visit rejected"; "visit retry"]))

primitive \nodoc\ _RejectCompletion is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectSample(_RejectCompletion))

primitive \nodoc\ _RejectPending is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectSample(_RejectPending))

primitive \nodoc\ _RejectLast is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectSample(_RejectLast))

primitive \nodoc\ _RejectLimit is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectSample(_RejectLimit))

primitive \nodoc\ _RejectThenFail is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectSample(_RejectThenFail))

primitive \nodoc\ _RejectReset is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectSample(_RejectReset))

type _RejectCase is
  ( _RejectCompletion | _RejectPending | _RejectLast | _RejectLimit |
    _RejectThenFail | _RejectReset )

class \nodoc\ iso _RejectSample is StatefulProperty[USize, USize, _NoOp]
  let _case: _RejectCase
  var _previous: (PropertyHelper | None) = None

  new iso create(which: _RejectCase) => _case = which

  fun name(): String => "retry"

  fun params(): PropertyParams =>
    let samples: USize =
      match \exhaustive\ _case
      | _RejectLimit | _RejectLast => 1
      | _RejectReset => 4
      | _RejectCompletion | _RejectPending | _RejectThenFail => 2
      end
    let retries: USize = if _case is _RejectLimit then 0 else 1 end
    PropertyParams(samples, 42, 0, retries where regression_db' = false)

  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => 1

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    if _case is _RejectThenFail then
      h.classify("attempt")
      h.tabulate("steps", "command")
    end

    match \exhaustive\ _previous = None
    | None =>
      _previous = h
      h.log("visit rejected")
      match \exhaustive\ _case
      | _RejectCompletion =>
        h.long_test(500_000_000)
        h.complete(true)
      | _RejectPending =>
        h.long_test(500_000_000)
        h.expect_action("discarded")
        h.cover(false, "excluded", 100)
        h.fail("discarded assertion")
        h.target(F64(0) / F64(0))
      | _RejectLast | _RejectLimit =>
        h.long_test(500_000_000)
        h.expect_action("discarded")
        if _case is _RejectLimit then h.target(F64(0) / F64(0)) end
      | _RejectThenFail | _RejectReset => None
      end
      StepReject
    | let old: PropertyHelper =>
      h.log("visit retry")
      match \exhaustive\ _case
      | _RejectCompletion =>
        h.expect_action("pending")
        old.complete_action("pending")
        old.complete(true)
      | _RejectPending =>
        h.cover(true, "accepted", 100)
        h.expect_action("current")
        old.fail("late assertion")
        h.complete_action("current")
      | _RejectThenFail => h.fail("retry failure")
      | _RejectReset | _RejectLast | _RejectLimit => None
      end
      _NoOp
    end

primitive \nodoc\ _RejectEarlierStep is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectFailedInvariant)

class \nodoc\ iso _RejectFailedInvariant
  is StatefulProperty[USize, USize, _NoOp]
  var _calls: USize = 0

  fun name(): String => "reject_failed_invariant"

  fun params(): PropertyParams =>
    // Seed 42 gives the first sample two steps.
    PropertyParams(2, 42, 0 where regression_db' = false)

  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => 2

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    _calls = _calls + 1
    if _calls == 2 then
      h.log("visit rejected")
      StepReject
    else
      if _calls == 3 then h.log("visit retry") end
      _NoOp
    end

  fun invariant(
    ctx: StatefulContext[USize, USize] box,
    h: PropertyHelper)
    : Bool
  =>
    if _calls == 1 then
      h.log("visit invariant")
      return h.assert_true(false)
    end
    true

primitive \nodoc\ _RejectAfterAbort is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "reject_after_abort"

        fun apply(outer: TestHelper) ? =>
          let prop =
            object iso is StatefulProperty[USize, USize, _NoOp]
              let _outer: TestHelper = outer
              fun name(): String => "reject"
              fun params(): PropertyParams =>
                PropertyParams(2, 42 where regression_db' = false)
              fun initial_sut(): USize => 0
              fun initial_model(): USize => 0
              fun max_steps(): USize => 1

              fun ref step(
                ctx: StatefulContext[USize, USize],
                rnd: Randomness,
                h: PropertyHelper)
                : StepResult[_NoOp]
              =>
                h.log("visit rejected")
                _outer.complete(false)
                h.fail("discarded assertion")
                StepReject
            end
          _StatefulPropertyTest[USize, USize, _NoOp](consume prop).apply(outer)?
      end)
