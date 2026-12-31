type _ReportCase is (_AsyncReport | _AssertionReport | _ZeroStepReport)

class \nodoc\ iso _StatefulReportTest is UnitTest
  let _case: _ReportCase

  new iso create(which: _ReportCase) => _case = which

  fun name(): String =>
    "stateful/report/" +
      match \exhaustive\ _case
      | _AsyncReport => "async"
      | _AssertionReport => "assertion"
      | _ZeroStepReport => "zero"
      end

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    let commands =
      if _case is _ZeroStepReport then "" else "    1. no-op\n" end
    let report: String =
      "Property failed for sample \n  Seed: 42\n  Commands:\n" +
        commands + " (after 0 shrinks)"
    let errors: Array[String] val =
      if _case is _AsyncReport then
        [report]
      else
        [report; "wrong result"]
      end
    let reporter = _SampleReporter(h, [], errors, "Step failure")
    PonyTest(_TestEnv(h, ["test"]), _case, reporter)

primitive \nodoc\ _AsyncReport is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_ReportSteps(_AsyncReport))

primitive \nodoc\ _ZeroStepReport is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_ReportSteps(_ZeroStepReport))

primitive \nodoc\ _AssertionReport is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_ReportSteps(_AssertionReport))

class \nodoc\ iso _ReportSteps is StatefulProperty[USize, USize, _NoOp]
  let _case: _ReportCase

  new iso create(which: _ReportCase) => _case = which

  fun name(): String => "report"

  fun params(): PropertyParams =>
    let budget: USize = if _case is _AsyncReport then 1 else 0 end
    PropertyParams(1, 42, budget where regression_db' = false)

  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => if _case is _ZeroStepReport then 0 else 1 end

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    if _case is _AsyncReport then
      h.long_test(2_000_000_000)
      h.complete(false)
    else
      h.fail("wrong result")
    end
    _NoOp

  fun final_check(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    if _case is _ZeroStepReport then h.fail("wrong result") end
    true
