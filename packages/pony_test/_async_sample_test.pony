use "files"

actor \nodoc\ _SampleReporter is TestReporter
  """
  Compare the result and diagnostics with the expected outcome.
  The visit markers record the order of property calls and callbacks.
  """
  let _h: TestHelper
  let _visits: Array[String] val
  let _errors: Array[String] val
  let _forbidden: String

  new create(
    h: TestHelper,
    visits: Array[String] val,
    errors: Array[String] val = recover val Array[String] end,
    forbidden: String = "")
  =>
    _h = h
    _visits = visits
    _errors = errors
    _forbidden = forbidden

  be test_started(name: String) => None
  be test_complete(result: TestResult) => None

  be testing_complete(results: Array[TestResult] val) =>
    _h.assert_eq[USize](1, results.size())
    for result in results.values() do
      let visits = Array[String]
      let log: String = "\n".join(result.log.values())
      _h.assert_eq[Bool](_errors.size() == 0, result.passed, log)
      for msg in result.log.values() do
        if msg.at("visit") then visits.push(msg) end
      end
      _h.assert_array_eq[String](_visits, visits, log)
      for msg in _errors.values() do
        _h.assert_eq[USize](1, log.count(msg), msg + "\n" + log)
      end
      if _forbidden.size() > 0 then
        _h.assert_false(log.contains(_forbidden), log)
      end
      let timeout = "Test timed out without completing"
      _h.assert_eq[Bool](
        _errors.contains(timeout, {(a, b) => a == b }),
        log.contains(timeout),
        log)
    end
    _h.complete(true)

actor \nodoc\ _SampleCallback
  var _first: (PropertyHelper | None) = None

  be finish(h: PropertyHelper, explicit: Bool = false) =>
    match \exhaustive\ _first
    | None => _first = h
    | let old: PropertyHelper => old.fail("stale failure")
    end
    h.log("visit callback")
    if explicit then
      h.complete(true)
    else
      h.complete_action("callback")
    end

class \nodoc\ iso _QueuedAsyncSamples is UnitTest
  fun name(): String => "async_action/queued"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test(_QueuedAsyncInner)
      end
    let visits: Array[String] val =
      [ "visit A"; "visit callback"; "visit A"; "visit callback"
        "visit B"; "visit callback"; "visit B"; "visit callback"]
    let reporter = _SampleReporter(h, visits)
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _QueuedAsyncInner is UnitTest
  fun name(): String => "queued"

  fun apply(h: TestHelper) ? =>
    h.long_test(10_000_000_000)
    let params = PropertyParams(2, 42 where regression_db' = false)
    let gen = recover val Generators.u8() end
    let callback = _SampleCallback
    for which in ["A"; "B"].values() do
      h.for_all[U8](gen, params)({(x, ph) =>
        ph.long_test(10_000_000_000)
        ph.log("visit " + which)
        ph.expect_action("callback")
        callback.finish(ph, which == "B")
      })?
    end

class \nodoc\ iso _QueuedAsyncFailure is UnitTest
  fun name(): String => "async_action/queued_failure"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test(
            object iso is UnitTest
              fun name(): String => "queue"
              fun apply(inner: TestHelper) ? =>
                inner.long_test(5_000_000_000)
                let params =
                  PropertyParams(1, 42, 0 where regression_db' = false)
                let gen = recover val Generators.unit[U8](42) end
                inner.for_all[U8](gen, params)(
                  {(x, ph) => ph.log("visit A") })?
                inner.for_all[U8](gen, params)({(x, ph) =>
                  ph.log("visit B")
                  ph.complete(false)
                })?
            end)
      end
    let reporter =
      _SampleReporter(
        h,
        ["visit A"; "visit B"],
        ["Property failed for sample 42"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _ThrowWithPendingAction is UnitTest
  fun name(): String => "async_action/throw_with_pending_action"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(
            object iso is Property[U8]
              fun name(): String => "pending"
              fun gen(): Generator[U8] => Generators.unit[U8](42)
              fun params(): PropertyParams =>
                PropertyParams(2, 42 where regression_db' = false)
              fun ref property(x: U8, ph: PropertyHelper) ? =>
                ph.long_test(5_000_000_000)
                ph.log("visit")
                ph.expect_action("pending")
                error
            end)
      end
    let reporter =
      _SampleReporter(h, ["visit"], ["Property failed for sample 42"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _SecondVisitFailure is UnitTest
  fun name(): String => "async_action/second_failure"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(
            object iso is Property[U8]
              var _calls: USize = 0
              fun name(): String => "second"
              fun gen(): Generator[U8] => Generators.u8()
              fun params(): PropertyParams =>
                PropertyParams(4, 42, 0 where regression_db' = false)
              fun ref property(x: U8, ph: PropertyHelper) =>
                _calls = _calls + 1
                ph.long_test(10_000_000_000)
                ph.log("visit")
                ph.expect_action("ok")
                if _calls == 2 then ph.fail("second visit") end
                ph.complete_action("ok")
            end)
      end
    let reporter =
      _SampleReporter(
        h,
        ["visit"; "visit"],
        ["second visit"; "Property failed for sample"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _LateAsyncSwitch is UnitTest
  fun name(): String => "async_action/late_switch"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(
            object iso is Property[U8]
              var _first: Bool = true
              fun name(): String => "switch"
              fun gen(): Generator[U8] => Generators.u8()
              fun params(): PropertyParams =>
                PropertyParams(3, 42 where regression_db' = false)
              fun ref property(x: U8, ph: PropertyHelper) =>
                ph.log("visit")
                if _first = false then return end
                ph.long_test(250_000_000)
                ph.expect_action("done")
                ph.complete_action("done")
                ph.expect_action("pending")
            end)
      end
    let reporter =
      _SampleReporter(
        h,
        ["visit"; "visit"],
        [ "Test timed out without completing"
          "Property action never completed: pending"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _AsyncThrowTest is UnitTest
  fun name(): String => "async_action/throw"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(
            object iso is Property[U8]
              fun name(): String => "throw"
              fun gen(): Generator[U8] => Generators.u8()
              fun params(): PropertyParams =>
                PropertyParams(2, 42, 0 where regression_db' = false)
              fun ref property(x: U8, ph: PropertyHelper) ? =>
                ph.long_test(5_000_000_000)
                ph.log("visit")
                ph.fail("before throw")
                ph.complete(true)
                error
            end)
      end
    let reporter =
      _SampleReporter(
        h,
        ["visit"],
        ["before throw"; "Property failed for sample"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

class \nodoc\ iso _GenerationErrorTest is UnitTest
  fun name(): String => "async_action/generation_error"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          test.property(_ErroringGeneratorProperty)
      end
    let reporter =
      _SampleReporter(
        h,
        recover val Array[String] end,
        ["Unable to generate samples"])
    PonyTest(_TestEnv(h, ["test"]), list, reporter)

primitive \nodoc\ _ReplayPass is TestList
  fun tag tests(test: PonyTest) =>
    test.property(_AsyncReplayProperty(_ReplayPass))

primitive \nodoc\ _ReplayFail is TestList
  fun tag tests(test: PonyTest) =>
    test.property(_AsyncReplayProperty(_ReplayFail))

primitive \nodoc\ _ReplayThrow is TestList
  fun tag tests(test: PonyTest) =>
    test.property(_AsyncReplayProperty(_ReplayThrow))

primitive \nodoc\ _ReplayPending is TestList
  fun tag tests(test: PonyTest) =>
    test.property(_AsyncReplayProperty(_ReplayPending))

type _ReplayOutcome is
  (_ReplayPass | _ReplayFail | _ReplayThrow | _ReplayPending)

class \nodoc\ iso _AsyncReplayTest is UnitTest
  let _outcome: _ReplayOutcome
  var _dir: (FilePath | None) = None

  new iso create(outcome: _ReplayOutcome) => _outcome = outcome

  fun name(): String =>
    "regression/integration/async_replay/" +
      match \exhaustive\ _outcome
      | _ReplayPass => "pass"
      | _ReplayFail => "fail"
      | _ReplayThrow => "throw"
      | _ReplayPending => "pending"
      end

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let choices: Array[_Choice val] val = [_IntChoice(10, 1, 100, 1)]
    let second: Array[_Choice val] val = [_IntChoice(20, 1, 100, 1)]
    _RegressionDb.save(dir, "replay", choices, h)
    _RegressionDb.save_indexed(dir, "replay", 2, second, h)

    h.long_test(30_000_000_000)
    let failure = "Stored regression still fails for \"replay\": 20"
    let reporter =
      match \exhaustive\ _outcome
      | _ReplayPass =>
        let visits: Array[String] val =
          [ "visit 10"; "visit callback"; "visit 20"
            "visit callback"; "visit random"]
        _SampleReporter(h, visits)
      | _ReplayFail =>
        _SampleReporter(h, ["visit 10"; "visit 20"], ["second replay"; failure])
      | _ReplayThrow =>
        _SampleReporter(h, ["visit 10"; "visit 20"], [failure])
      | _ReplayPending =>
        _SampleReporter(
          h,
          ["visit 10"],
          [ "Test timed out without completing"
            "Property action never completed: pending"])
      end
    PonyTest(_SampleEnv(h, dir), _outcome, reporter)

  fun ref tear_down(h: TestHelper) =>
    match _dir
    | let dir: FilePath =>
      let remaining = _RegressionDb.load(dir, "replay", h)
      if _outcome is _ReplayPass then
        h.assert_eq[USize](0, remaining.size())
      else
        h.assert_eq[USize](2, remaining.size())
        try
          h.assert_eq[I128](10, (remaining(0)?(0)? as _IntChoice).value)
          h.assert_eq[I128](20, (remaining(1)?(0)? as _IntChoice).value)
        else
          h.fail("missing replay inputs")
        end
      end
      dir.remove()
    end

class \nodoc\ iso _AsyncReplayProperty is Property[U8]
  let _outcome: _ReplayOutcome
  let _callback: _SampleCallback = _SampleCallback
  var _calls: USize = 0

  new iso create(outcome: _ReplayOutcome) => _outcome = outcome

  fun name(): String => "replay"
  fun gen(): Generator[U8] => Generators.u8(1, 100)
  fun params(): PropertyParams => PropertyParams(1, 42)

  fun ref property(x: U8, h: PropertyHelper) ? =>
    _calls = _calls + 1
    if _outcome is _ReplayPending then
      h.long_test(250_000_000)
      h.log("visit " + x.string())
      h.expect_action("ready")
      h.complete_action("ready")
      h.expect_action("pending")
      return
    end
    h.long_test(5_000_000_000)
    if _calls > 2 then
      h.log("visit random")
      h.complete(true)
      return
    end
    h.log("visit " + x.string())
    if _outcome is _ReplayPass then
      h.expect_action("callback")
      h.expect_action("ready")
      h.complete_action("ready")
      _callback.finish(h)
    elseif _calls == 1 then
      h.complete(true)
    elseif _outcome is _ReplayFail then
      h.fail("second replay")
      h.complete(true)
    else
      h.expect_action("pending")
      h.complete(true)
      error
    end

primitive \nodoc\ _SampleCompletionTests is TestList
  fun tag tests(test: PonyTest) =>
    _UnitActionTests.tests(test)
    let both: Array[String] val = ["visit A"; "visit B"]
    let pending: Array[String] val =
      [ "Long test, timeout 500000000"
        "Test timed out without completing"
        "Property action never completed: b"
        "timer fired"]
    test(_CheckSampleRun("outer_success", _OuterSuccess, ["visit"; "visit"]))
    let empty: Array[String] val = recover val Array[String] end
    test(_CheckSampleRun("empty", _EmptyThenLong, empty))
    test(
      _CheckSampleRun(
        "outer_failure",
        _OuterAbort,
        ["visit A"],
        ["Action failed: abort"]))
    test(
      _CheckSampleRun(
        "outer_delayed",
        _OuterDelayed,
        both,
        ["Property failed for sample 42"]))
    test(
      _CheckSampleRun(
        "outer_complete_false",
        _OuterFailure,
        ["visit A"],
        ["Complete(false) called"]))
    test(
      _CheckSampleRun(
        "throw_after_success",
        _ThrowAfterSuccess,
        ["visit"],
        ["Property failed for sample"]))
    test(_CheckSampleRun("unit_timeout", _UnitDeadline, both, pending))
    test(_CheckSampleRun("property_timeout", _PropertyDeadline, both, pending))
    test(_CheckSampleRun("fallback_timeout", _FallbackDeadline, both, pending))
    test(_CheckSampleRun("outer_pending", _OuterPending, both, pending))
    let nan: Array[String] val = ["Property failed: target() called with NaN"]
    test(_CheckSampleRun("nan", _AsyncNaN, ["visit"], nan))
    test(_CheckSampleRun("nan_before_long_test", _LateLongNaN, ["visit"], nan))
    test(_CheckSampleRun("nested_nan", _NestedNaN, ["visit A"], nan))
    test(
      _CheckSampleRun(
        "early_failure",
        _AbortBeforeStart,
        empty,
        ["Action failed: abort"]))
    test(
      _CheckSampleRun(
        "explicit_then_timer",
        _ExplicitThenTimer,
        ["visit 91"; "visit 8"],
        pending))
    test(
      _CheckSampleRun(
        "insufficient_coverage",
        _AsyncCoverage,
        ["visit A"; "visit A"],
        [ "Property failed: insufficient coverage"
          "Insufficient coverage: never 0.0% < 100.0% required"]))
    let draws: Array[String] val = ["visit 91"; "visit 46"]
    let reduced: Array[String] val =
      ["Property failed for sample 46 (after 1 shrinks)"]
    test(_CheckSampleRun("shrink_failure", _ShrinkFailure, draws, reduced))
    test(_CheckSampleRun("shrink_throw", _ShrinkThrow, draws, reduced))
    test(
      _CheckSampleRun(
        "shrink_switch",
        _ShrinkSwitch,
        draws,
        ["Property failed for sample 91 (after 0 shrinks)"]))

class \nodoc\ iso _CheckSampleRun is UnitTest
  let _name: String
  let _list: TestList tag
  let _visits: Array[String] val
  let _errors: Array[String] val
  let _forbidden: String

  new iso create(
    suffix: String,
    list: TestList tag,
    visits: Array[String] val,
    errors: Array[String] val = recover val Array[String] end,
    forbidden: String = "")
  =>
    _name = "async_action/" + suffix
    _list = list
    _visits = visits
    _errors = errors
    _forbidden = forbidden

  fun name(): String => _name

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    let reporter = _SampleReporter(h, _visits, _errors, _forbidden)
    PonyTest(_TestEnv(h, ["test"; "--verbose"]), _list, reporter)

primitive \nodoc\ _OuterSuccess is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "registered"
        fun apply(h: TestHelper) ? =>
          h.long_test(5_000_000_000)
          let params = PropertyParams(2, 42 where regression_db' = false)
          h.for_all[U8](recover val Generators.unit[U8](42) end, params)(
            {(x, ph) => ph.log("visit") })?
          h.complete(true)
          h.expect_action("late")
      end)

primitive \nodoc\ _EmptyThenLong is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "empty"
        fun apply(h: TestHelper) ? =>
          let params = PropertyParams(0, 42 where regression_db' = false)
          h.for_all[U8](recover val Generators.unit[U8](42) end, params)(
            {(x, ph) => ph.log("visit") })?
          h.long_test(500_000_000)
          h.complete(true)
      end)

primitive \nodoc\ _OuterAbort is TestList
  fun tag tests(test: PonyTest) => test(_QueueInner(_OuterAbort))

primitive \nodoc\ _OuterFailure is TestList
  fun tag tests(test: PonyTest) => test(_QueueInner(_OuterFailure))

primitive \nodoc\ _OuterDelayed is TestList
  fun tag tests(test: PonyTest) => test(_QueueInner(_OuterDelayed))

primitive \nodoc\ _UnitDeadline is TestList
  fun tag tests(test: PonyTest) => test(_QueueInner(_UnitDeadline))

primitive \nodoc\ _FallbackDeadline is TestList
  fun tag tests(test: PonyTest) => test(_QueueInner(_FallbackDeadline))

primitive \nodoc\ _OuterPending is TestList
  fun tag tests(test: PonyTest) => test(_QueueInner(_OuterPending))

type _QueueCase is
  ( _OuterAbort | _OuterDelayed | _UnitDeadline | _FallbackDeadline |
    _OuterPending | _OuterFailure )

class \nodoc\ iso _QueueInner is UnitTest
  let _case: _QueueCase

  new iso create(which: _QueueCase) => _case = which

  fun name(): String => "queue"

  fun timed_out(h: TestHelper) => h.log("timer fired")

  fun apply(h: TestHelper) ? =>
    let which = _case
    let gen = recover val Generators.unit[U8](42) end
    let timeout: U64 =
      if which is _FallbackDeadline then 500_000_000 else 30_000_000_000 end
    let params =
      PropertyParams(1, 42 where timeout' = timeout, regression_db' = false)
    if which isnt _FallbackDeadline then h.long_test(500_000_000) end
    if which is _OuterAbort then h.expect_action("abort") end
    h.for_all[U8](gen, params)({(x, ph) =>
      ph.log("visit A")
      match \exhaustive\ which
      | _OuterAbort =>
        ph.expect_action("pending")
        h.fail_action("abort")
      | _OuterFailure =>
        ph.expect_action("pending")
        h.complete(false)
      | _OuterDelayed => h.complete(true)
      | _FallbackDeadline => ph.long_test(1_000_000_000)
      | _UnitDeadline | _OuterPending => None
      end
    })?
    h.for_all[U8](gen, params)({(x, ph) =>
      ph.log("visit B")
      match \exhaustive\ which
      | _OuterAbort | _OuterFailure | _OuterDelayed => ph.complete(false)
      | _OuterPending =>
        ph.expect_action("b")
        h.complete(true)
      | _UnitDeadline | _FallbackDeadline =>
        if which is _UnitDeadline then ph.long_test(30_000_000_000) end
        ph.expect_action("a")
        ph.complete_action("a")
        ph.expect_action("b")
      end
    })?

primitive \nodoc\ _PropertyDeadline is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "separate timers"
        fun timed_out(h: TestHelper) => h.log("timer fired")

        fun apply(h: TestHelper) ? =>
          let gen = recover val Generators.unit[U8](42) end
          let params = PropertyParams(1, 42 where regression_db' = false)
          h.for_all[U8](gen, params)({(x, first) ? =>
            first.log("visit A")
            first.long_test(1_000_000_000)
            h.for_all[U8](gen, params)({(y, second) =>
              second.log("visit B")
              first.long_test(1_000_000_000)
              second.long_test(500_000_000)
              second.expect_action("b")
            })?
          })?
      end)

primitive \nodoc\ _LateLongNaN is TestList
  fun tag tests(test: PonyTest) => test.property(_TargetNaN(false))

primitive \nodoc\ _AsyncNaN is TestList
  fun tag tests(test: PonyTest) => test.property(_TargetNaN(true))

class \nodoc\ iso _TargetNaN is Property[U8]
  let _early: Bool

  new iso create(early: Bool) => _early = early

  fun name(): String => "nan"
  fun gen(): Generator[U8] => Generators.unit[U8](42)

  fun params(): PropertyParams =>
    PropertyParams(2, 42 where regression_db' = false)

  fun ref property(x: U8, h: PropertyHelper) =>
    h.log("visit")
    if _early then h.long_test(500_000_000) end
    h.target(F64(0) / F64(0))
    if not _early then h.long_test(500_000_000) end

primitive \nodoc\ _ShrinkFailure is TestList
  fun tag tests(test: PonyTest) => test.property(_ShrinkSample(_ShrinkFailure))

primitive \nodoc\ _ShrinkThrow is TestList
  fun tag tests(test: PonyTest) => test.property(_ShrinkSample(_ShrinkThrow))

primitive \nodoc\ _ShrinkSwitch is TestList
  fun tag tests(test: PonyTest) => test.property(_ShrinkSample(_ShrinkSwitch))

type _ShrinkCase is (_ShrinkFailure | _ShrinkThrow | _ShrinkSwitch)

class \nodoc\ iso _ShrinkSample is Property[U8]
  let _case: _ShrinkCase
  var _calls: USize = 0

  new iso create(which: _ShrinkCase) => _case = which

  fun name(): String => "shrink"
  fun gen(): Generator[U8] => Generators.u8(1, 100)

  fun params(): PropertyParams =>
    PropertyParams(1, 42, 1 where regression_db' = false)

  fun ref property(x: U8, h: PropertyHelper) ? =>
    _calls = _calls + 1
    // Passing candidates do not count against the reduction limit.
    if (_case isnt _ShrinkSwitch) or (_calls <= 2) then
      h.log("visit " + x.string())
    end
    match \exhaustive\ _case
    | _ShrinkSwitch =>
      if _calls == 1 then error end
      h.long_test(1_000_000_000)
      h.complete(true)
    | _ShrinkFailure =>
      h.long_test(1_000_000_000)
      h.complete(false)
    | _ShrinkThrow =>
      h.long_test(1_000_000_000)
      h.expect_action("pending")
      error
    end

primitive \nodoc\ _AbortBeforeStart is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "early failure"
        fun apply(h: TestHelper) ? =>
          h.long_test(1_000_000_000)
          h.expect_action("abort")
          let params = PropertyParams(1, 42 where regression_db' = false)
          h.for_all[U8](recover val Generators.unit[U8](42) end, params)(
            {(x, ph) => ph.log("visit") })?
          h.fail_action("abort")
      end)

primitive \nodoc\ _NestedNaN is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "nested"
        fun apply(h: TestHelper) ? =>
          let gen = recover val Generators.unit[U8](42) end
          let params = PropertyParams(2, 42 where regression_db' = false)
          h.for_all[U8](gen, params)({(x, ph) ? =>
            ph.log("visit A")
            ph.target(F64(0) / F64(0))
            h.for_all[U8](gen, params)({(y, inner) =>
              inner.log("visit B")
              inner.fail("nested failure")
            })?
          })?
      end)

primitive \nodoc\ _AsyncCoverage is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "coverage"
        fun apply(h: TestHelper) ? =>
          h.long_test(1_000_000_000)
          h.expect_action("unit")
          let gen = recover val Generators.unit[U8](42) end
          let params = PropertyParams(2, 42 where regression_db' = false)
          h.for_all[U8](gen, params)({(x, ph) =>
            ph.log("visit A")
            ph.cover(false, "never", 100)
            ph.complete(true)
          })?
          h.for_all[U8](gen, params)({(x, ph) => ph.log("visit B") })?
          h.complete_action("unit")
      end)

primitive \nodoc\ _ExplicitThenTimer is TestList
  fun tag tests(test: PonyTest) =>
    test(
      object iso is UnitTest
        fun name(): String => "explicit"
        fun timed_out(h: TestHelper) => h.log("timer fired")

        fun apply(h: TestHelper) ? =>
          let first = PropertyParams(1, 42 where regression_db' = false)
          h.for_all[U8](recover val Generators.unit[U8](42) end, first)(
            {(x, ph) => ph.long_test(1_000_000_000) })?
          let second = PropertyParams(2, 42 where regression_db' = false)
          h.for_all[U8](recover val Generators.u8(1, 100) end, second)(
            {(x, ph) =>
              ph.log("visit " + x.string())
              if x == 91 then
                ph.expect_action("optional")
                ph.complete(true)
              else
                ph.long_test(500_000_000)
                ph.expect_action("b")
              end
            })?
      end)

primitive \nodoc\ _ThrowAfterSuccess is TestList
  fun tag tests(test: PonyTest) =>
    test.property(
      object iso is Property[U8]
        fun name(): String => "throw after success"
        fun gen(): Generator[U8] => Generators.u8()

        fun params(): PropertyParams =>
          PropertyParams(2, 42, 0 where regression_db' = false)

        fun ref property(x: U8, ph: PropertyHelper) ? =>
          ph.long_test(1_000_000_000)
          ph.log("visit")
          ph.complete(true)
          error
      end)

primitive \nodoc\ _SampleEnv
  fun apply(h: TestHelper, dir: FilePath): Env =>
    let vars: Array[String] val = ["PONYTEST_DB_DIR=" + dir.path]
    Env.create(
      h.env.root,
      h.env.input,
      h.env.out,
      h.env.err,
      recover val ["test"] end,
      vars,
      {(code: I32) => None })

primitive \nodoc\ _SyncMissing is TestList
  fun tag tests(test: PonyTest) => test.property(_FailAndMissCoverage(false))

primitive \nodoc\ _AsyncMissing is TestList
  fun tag tests(test: PonyTest) => test.property(_FailAndMissCoverage(true))

class \nodoc\ iso _FailAndMissCoverage is Property[U8]
  let _async: Bool

  new iso create(use_async: Bool) => _async = use_async

  fun name(): String => "missing"
  fun gen(): Generator[U8] => Generators.u8(1, 100)

  fun params(): PropertyParams =>
    PropertyParams(1, 42, 0 where max_distinct_failures' = 2)

  fun ref property(x: U8, h: PropertyHelper) ? =>
    if _async then h.long_test(1_000_000_000) end
    h.log("visit " + x.string())
    h.cover(false, "missing", 100)
    error

primitive \nodoc\ _ThrowWithNaN is TestList
  fun tag tests(test: PonyTest) =>
    test.property(
      object iso is Property[U8]
        fun name(): String => "missing"
        fun gen(): Generator[U8] => Generators.u8(1, 100)
        fun params(): PropertyParams => PropertyParams(1, 42, 0)

        fun ref property(x: U8, h: PropertyHelper) ? =>
          h.long_test(1_000_000_000)
          h.log("visit " + x.string())
          h.target(F64(0) / F64(0))
          error
      end)

type _SaveCase is (_SyncMissing | _AsyncMissing | _ThrowWithNaN)

class \nodoc\ iso _SaveFailingSample is UnitTest
  let _list: _SaveCase
  var _dir: (FilePath | None) = None

  new iso create(list: _SaveCase) => _list = list

  fun name(): String =>
    "regression/integration/save_failure/" +
      match \exhaustive\ _list
      | _SyncMissing => "sync_coverage"
      | _AsyncMissing => "async_coverage"
      | _ThrowWithNaN => "nan"
      end

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    h.long_test(10_000_000_000)
    let errors: Array[String] val =
      if _list is _ThrowWithNaN then
        [ "Property failed: target() called with NaN score"
          "Property failed for sample 91 (after 0 shrinks)"]
      else
        [ "1 distinct failures found."
          "Property failed: insufficient coverage"
          "Insufficient coverage: missing 0.0% < 100.0% required"]
      end
    let reporter = _SampleReporter(h, ["visit 91"], errors)
    PonyTest(_SampleEnv(h, dir), _list, reporter)

  fun ref tear_down(h: TestHelper) =>
    match _dir
    | let dir: FilePath =>
      let saved = _RegressionDb.load(dir, "missing", h)
      h.assert_eq[USize](1, saved.size())
      try
        h.assert_eq[I128](91, (saved(0)?(0)? as _IntChoice).value)
      else
        h.fail("missing failing input")
      end
      dir.remove()
    end
