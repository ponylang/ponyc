use "files"

primitive \nodoc\ _RejectedSampleTests is TestList
  fun tag tests(test: PonyTest) =>
    let steps: Array[String] val = ["visit invariant"; "visit rejected"]
    let invariant = "Invariant failure at step 1"
    let before = "Property failed before StepReject"
    let once: Array[String] val = ["visit rejected"]
    let limit = "consecutive samples rejected"
    test(
      _CheckSampleRun(
        "reject_earlier_step",
        _RejectEarlierStep,
        steps,
        ["1. no-op"; invariant; "earlier assertion"]))
    test(
      _CheckSampleRun(
        "reject_invariant",
        _RejectInvariant,
        steps,
        ["1. no-op"; invariant],
        "earlier assertion"))
    test(
      _CheckSampleRun(
        "reject_invariant_limit",
        _RejectInvariantLimit,
        steps,
        ["1. no-op"; invariant],
        limit))
    test(
      _CheckSampleRun(
        "reject_assertion",
        _RejectAssertion,
        once,
        [before; "first assertion"]))
    test(
      _CheckSampleRun(
        "reject_failure", _RejectFailure, once, [before; "first failure"]))
    test(
      _CheckSampleRun(
        "reject_success_after_failure",
        _RejectSuccessAfterFailure,
        once,
        [before; "first failure"]))
    test(_CheckSampleRun("reject_false", _RejectFalse, once, [before]))
    test(
      _CheckSampleRun(
        "reject_action", _RejectAction, once, [before; "Action failed: bad"]))
    test(
      _CheckSampleRun(
        "reject_failed_last",
        _RejectFailedLast,
        once,
        [before; "last failure"]))
    test(
      _CheckSampleRun(
        "reject_failed_limit",
        _RejectFailedLimit,
        once,
        [before; "last failure"],
        limit))
    test(
      _CheckSampleRun(
        "reject_twice",
        _RejectTwice,
        ["visit rejected"; "visit retry"],
        [before; "current failure"],
        "late assertion"))
    test(_SaveBeforeRejection)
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
        old.complete(false)
        old.fail_action("current")
        h.complete_action("current")
      | _RejectThenFail => h.fail("retry failure")
      | _RejectReset | _RejectLast | _RejectLimit => None
      end
      _NoOp
    end

primitive \nodoc\ _RejectEarlierStep is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectFailedInvariant)

primitive \nodoc\ _RejectInvariant is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectFailedInvariant(false))

primitive \nodoc\ _RejectInvariantLimit is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_RejectFailedInvariant(false, 0))

class \nodoc\ iso _RejectFailedInvariant
  is StatefulProperty[USize, USize, _NoOp]
  var _calls: USize = 0
  let _assertion: Bool
  let _limit: USize

  new iso create(assertion: Bool = true, limit: USize = 1) =>
    _assertion = assertion
    _limit = limit

  fun name(): String => "reject_failed_invariant"

  fun params(): PropertyParams =>
    // Seed 42 gives the first sample two steps.
    PropertyParams(2, 42, 0, _limit where regression_db' = false)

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
      if _assertion then h.assert_true(false, "earlier assertion") end
      return false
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

primitive \nodoc\ _RejectAssertion is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectAssertion))

primitive \nodoc\ _RejectFailure is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectFailure))

primitive \nodoc\ _RejectSuccessAfterFailure is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectSuccessAfterFailure))

primitive \nodoc\ _RejectFalse is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectFalse))

primitive \nodoc\ _RejectAction is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectAction))

primitive \nodoc\ _RejectFailedLast is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectFailedLast))

primitive \nodoc\ _RejectFailedLimit is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectFailedLimit))

primitive \nodoc\ _RejectTwice is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectTwice))

primitive \nodoc\ _RejectPrevious is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_FailAndReject(_RejectPrevious))

type _RejectFailureCase is
  ( _RejectAssertion | _RejectFailure | _RejectSuccessAfterFailure
  | _RejectFalse | _RejectAction | _RejectFailedLast | _RejectFailedLimit
  | _RejectTwice | _RejectPrevious )

class \nodoc\ iso _FailAndReject is StatefulProperty[USize, USize, _NoOp]
  let _case: _RejectFailureCase
  var _previous: (PropertyHelper | None) = None

  new iso create(which: _RejectFailureCase) => _case = which

  fun name(): String => "reject_failure"

  fun params(): PropertyParams =>
    match _case
    | _RejectPrevious =>
      PropertyParams(2, 42, 0 where max_distinct_failures' = 2)
    | _RejectFailedLimit =>
      PropertyParams(1, 42, 0, 0 where regression_db' = false)
    | _RejectFailedLast =>
      PropertyParams(1, 42, 0, 1 where regression_db' = false)
    | _RejectTwice =>
      PropertyParams(3, 42, 0, 2 where regression_db' = false)
    else
      PropertyParams(2, 42, 0, 1 where regression_db' = false)
    end

  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => 1

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    match _previous = h
    | let old: PropertyHelper =>
      h.log("visit retry")
      if _case is _RejectTwice then
        old.fail("late assertion")
        h.fail("current failure")
        return StepReject
      elseif _case is _RejectPrevious then
        rnd.u8(75, 75)
        h.fail("another failure")
        return StepReject
      end
      return _NoOp
    end

    if _case is _RejectPrevious then
      h.log("visit first")
      rnd.u8(25, 25)
      return StepFail
    end

    h.log("visit rejected")
    match \exhaustive\ _case
    | _RejectAssertion => h.assert_true(false, "first assertion")
    | _RejectFailedLast | _RejectFailedLimit => h.fail("last failure")
    | _RejectTwice | _RejectPrevious => None
    | _RejectFailure | _RejectSuccessAfterFailure =>
      h.long_test(500_000_000)
      h.expect_action("pending")
      h.fail("first failure")
      if _case is _RejectSuccessAfterFailure then h.complete(true) end
    | _RejectFalse =>
      h.long_test(500_000_000)
      h.complete(false)
    | _RejectAction =>
      h.long_test(500_000_000)
      h.expect_action("bad")
      h.fail_action("bad")
    end
    StepReject

class \nodoc\ iso _SaveBeforeRejection is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression/integration/save_before_rejection"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    h.long_test(10_000_000_000)
    let reporter =
      _SampleReporter(
        h,
        ["visit first"; "visit retry"],
        [ "1 distinct failures found."
          "another failure"
          "Property failed before StepReject"])
    PonyTest(_SampleEnv(h, dir), _RejectPrevious, reporter)

  fun ref tear_down(h: TestHelper) =>
    match _dir
    | let dir: FilePath =>
      let saved = _RegressionDb.load(dir, "reject_failure", h)
      h.assert_eq[USize](1, saved.size())
      try
        h.assert_eq[I128](25, (saved(0)?(1)? as _IntChoice).value)
      else
        h.fail("missing earlier failure")
      end
      dir.remove()
    end
