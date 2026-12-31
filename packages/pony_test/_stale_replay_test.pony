use "files"

class \nodoc\ iso _StaleReplayTest is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression/integration/stale/steps"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let choices: Array[_Choice val] val =
      [_IntChoice(3, 1, 3, 1); _BoolChoice(true)]
    _RegressionDb.save(dir, "resume", choices, h)
    let later: Array[_Choice val] val =
      [_IntChoice(1, 1, 3, 1); _BoolChoice(false); _BoolChoice(true)]
    _RegressionDb.save_indexed(dir, "resume", 2, later, h)
    let vars: Array[String] val = ["PONYTEST_DB_DIR=" + dir.path]
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"; "--verbose"] end,
        vars,
        {(code: I32) => None })
    h.long_test(10_000_000_000)
    PonyTest(env, _ReplaySteps, _ReplayResults(h, dir))

  fun ref tear_down(h: TestHelper) =>
    try (_dir as FilePath).remove() end

primitive \nodoc\ _ReplaySteps is TestList
  fun tag tests(test: PonyTest) =>
    test.stateful_property(_ResumeAfterReplay)
    test.stateful_property(_ShortCandidate("fixed"))
    test.stateful_property(_ShortCandidate("extra"))
    test.stateful_property(_ShortCandidate("reject"))

class \nodoc\ iso _ResumeAfterReplay is StatefulProperty[USize, USize, _NoOp]
  fun name(): String => "resume"
  fun params(): PropertyParams => PropertyParams(1, 42, 0)
  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => 3

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    if ctx.model == 1 then
      h.log("second step")
      rnd.u8()
    elseif ctx.model == 0 then
      // Only the stored example can supply true.
      if rnd.biased_bool(0, 1) then
        ctx.model = 1
        h.log("first step")
        h.long_test(1_000_000_000)
        h.expect_action("discarded")
      elseif rnd.biased_bool(0, 1) then
        ctx.model = 2
        h.log("later input")
      else
        ctx.model = 2
        h.log("fresh sample")
        h.long_test(2_000_000_000)
        h.expect_action("fresh")
        h.complete_action("fresh")
      end
    end
    _NoOp

class \nodoc\ iso _ShortCandidate is StatefulProperty[USize, USize, _NoOp]
  let _name: String

  new iso create(name': String) => _name = name'
  fun name(): String => _name
  fun params(): PropertyParams => PropertyParams(1, 42, 1)
  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => 1

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    if _name == "fixed" then
      h.log("fixed " + rnd.u8(7, 7).string())
      return StepFail
    end
    let x = rnd.u8(1, 100)
    if x < 50 then
      ctx.model = 1
      h.log("invalid candidate")
      h.fail("discarded assertion")
      if _name == "reject" then
        h.long_test(1_000_000_000)
        h.expect_action("discarded")
        return StepReject
      end
      rnd.u8()
    else
      h.fail("valid failure " + x.string())
    end
    _NoOp

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    if ctx.model == 1 then h.log("discarded invariant") end
    true

  fun final_check(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    if ctx.model == 1 then h.log("discarded final check") end
    true

actor \nodoc\ _ReplayResults is TestReporter
  let _h: TestHelper
  let _dir: FilePath

  new create(h: TestHelper, dir: FilePath) =>
    _h = h
    _dir = dir

  be test_started(name: String) => None
  be test_complete(result: TestResult) => None

  be testing_complete(results: Array[TestResult] val) =>
    let names = Array[String]
    for result in results.values() do
      names.push(result.name)
      let log: String = result.name + "\n" + "\n".join(result.log.values())
      _h.assert_false(log.contains("discarded"), log)
      _h.assert_false(log.contains("Test timed out"), log)
      let inputs = _RegressionDb.load(_dir, result.name, _h)
      if result.name == "resume" then
        _h.assert_true(result.passed, log)
        _h.assert_eq[USize](0, inputs.size(), log)
        _h.assert_eq[USize](1, log.count("first step"), log)
        _h.assert_eq[USize](1, log.count("second step"), log)
        _h.assert_eq[USize](1, log.count("Skipping stale regression"), log)
        _h.assert_eq[USize](1, log.count("later input"), log)
        _h.assert_eq[USize](1, log.count("fresh sample"), log)
        try
          _h.assert_true(log.find("second step")? < log.find("later input")?)
          _h.assert_true(log.find("later input")? < log.find("fresh sample")?)
        else
          _h.fail(log)
        end
        _h.assert_true(log.contains("Long test, timeout 1000000000"), log)
        _h.assert_true(log.contains("duplicate long test"), log)
        _h.assert_true(log.contains("Action expected: fresh"), log)
        _h.assert_true(log.contains("Action completed: fresh"), log)
        continue
      end
      _h.assert_false(result.passed, log)
      _h.assert_true(log.contains("Property failed for sample"), log)
      _h.assert_eq[USize](1, inputs.size(), log)
      try
        let saved = inputs(0)?
        _h.assert_eq[USize](2, saved.size(), log)
        _h.assert_eq[I128](1, (saved(0)? as _IntChoice).value, log)
        let x = (saved(1)? as _IntChoice).value
        if result.name == "fixed" then
          _h.assert_eq[USize](2, log.count("fixed 7"), log)
          _h.assert_true(log.contains("after 0 shrinks"), log)
          _h.assert_eq[I128](7, x, log)
        else
          _h.assert_true(log.contains("invalid candidate"), log)
          _h.assert_true(log.contains("after 1 shrinks"), log)
          _h.assert_true(log.contains("valid failure 91"), log)
          _h.assert_true((x >= 50) and (x < 91), log)
          _h.assert_true(log.contains("valid failure " + x.string()), log)
          if result.name == "reject" then
            _h.assert_true(log.contains("Long test, timeout 1000000000"), log)
          end
        end
      else
        _h.fail("Missing saved step or draw\n" + log)
      end
    end
    _h.assert_array_eq[String](["resume"; "fixed"; "extra"; "reject"], names)
    _h.complete(true)

class \nodoc\ iso _FailedReplayTest is UnitTest
  var _dir: (FilePath | None) = None

  fun name(): String => "regression/integration/stale/failed"

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    for prop in _FailedReplays.names().values() do
      _RegressionDb.save(dir, prop, _FailedReplays.first(prop), h)
      _RegressionDb.save_indexed(dir, prop, 2, _FailedReplays.later(), h)
    end
    h.long_test(10_000_000_000)
    PonyTest(_SampleEnv(h, dir), _FailedReplays, _FailedReplayResults(h))

  fun ref tear_down(h: TestHelper) =>
    try
      let dir = _dir as FilePath
      for prop in _FailedReplays.names().values() do
        let saved = _RegressionDb.load(dir, prop, h)
        h.assert_eq[USize](2, saved.size(), prop)
        try
          h.assert_true(_ChoiceSeqEq(_FailedReplays.first(prop), saved(0)?))
          h.assert_true(_ChoiceSeqEq(_FailedReplays.later(), saved(1)?))
        else
          h.fail("Missing inputs for " + prop)
        end
      end
      dir.remove()
    end

primitive \nodoc\ _FailedReplays is TestList
  fun names(): Array[String] val =>
    [ "before"; "invariant"; "both"; "step"; "complete"; "after"
      "rejected"; "action"; "invariant_rejected"; "short_reject"; "zero" ]

  fun tag tests(test: PonyTest) =>
    for prop in names().values() do
      test.stateful_property(_FailedReplay(prop))
    end

  fun first(prop: String): Array[_Choice val] val =>
    let count = _IntChoice(2, 1, 2, 1)
    if prop == "complete" then
      [count; _BoolChoice(true); _BoolChoice(false)]
    else
      [count; _BoolChoice(true)]
    end

  fun later(): Array[_Choice val] val =>
    [_IntChoice(1, 1, 2, 1); _BoolChoice(false); _BoolChoice(true)]

class \nodoc\ iso _FailedReplay is StatefulProperty[USize, USize, _NoOp]
  let _name: String

  new iso create(name': String) => _name = name'
  fun name(): String => _name
  fun params(): PropertyParams => PropertyParams(1, 42, 0)
  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => if _name == "zero" then 0 else 2 end

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    if ctx.model == 0 then
      if not rnd.biased_bool(0, 1) then
        h.log(
          if rnd.biased_bool(0, 1) then "later visit" else "fresh visit" end)
        return _NoOp
      end
      ctx.model = 1
      if _name == "before" then
        h.long_test(1_000_000_000)
        h.expect_action("unfinished")
        h.fail("earlier assertion")
      end
      return _NoOp
    end
    ctx.model = 2
    h.log("second visit")
    match _name
    | "invariant_rejected" => return StepReject
    | "rejected" =>
      h.fail("rejected assertion")
      return StepReject
    | "action" =>
      h.long_test(1_000_000_000)
      h.fail_action("rejected action")
      return StepReject
    end
    rnd.u8()
    match _name
    | "short_reject" => return StepReject
    | "both" | "step" => return StepFail
    | "complete" =>
      h.long_test(1_000_000_000)
      h.complete(false)
    | "after" => h.fail("later assertion")
    end
    _NoOp

  fun invariant(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    if ctx.model == 2 then h.log("unexpected invariant") end
    (_name != "invariant") and (_name != "both") and
      (_name != "invariant_rejected") and (_name != "short_reject")

  fun final_check(
    ctx: StatefulContext[USize, USize] box, h: PropertyHelper): Bool
  =>
    h.log("checked final state")
    _name != "zero"

actor \nodoc\ _FailedReplayResults is TestReporter
  let _h: TestHelper

  new create(h: TestHelper) => _h = h

  be test_started(name: String) => None
  be test_complete(result: TestResult) => None

  be testing_complete(results: Array[TestResult] val) =>
    let names = Array[String]
    for result in results.values() do
      names.push(result.name)
      let log: String = result.name + "\n" + "\n".join(result.log.values())
      _h.assert_false(result.passed, log)
      _h.assert_false(log.contains("Skipping stale regression"), log)
      _h.assert_false(log.contains("Test timed out"), log)
      _h.assert_false(log.contains("unexpected invariant"), log)
      _h.assert_false(log.contains("later visit"), log)
      _h.assert_false(log.contains("fresh visit"), log)
      if result.name == "zero" then
        _h.assert_true(log.contains("Stored regression still fails"), log)
        _h.assert_true(log.contains("Failure in final_check"), log)
        _h.assert_eq[USize](1, log.count("checked final state"), log)
        _h.assert_false(log.contains("second visit"), log)
        continue
      end
      _h.assert_false(log.contains("Stored regression still fails"), log)
      _h.assert_false(log.contains("checked final state"), log)
      _h.assert_eq[USize](1, log.count("second visit"), log)
      _h.assert_eq[USize](
        1, log.count("Property failed during incomplete replay"), log)
      match result.name
      | "invariant_rejected" | "rejected" | "action" =>
        _h.assert_true(log.contains("StepReject"), log)
      else
        _h.assert_true(log.contains("missing or mismatched choice"), log)
      end
      match result.name
      | "before" => _h.assert_true(log.contains("earlier assertion"), log)
      | "after" =>
        _h.assert_true(log.contains("later assertion"), log)
        _h.assert_true(log.contains("1. no-op\n    2. no-op"), log)
      | "rejected" => _h.assert_true(log.contains("rejected assertion"), log)
      | "action" =>
        _h.assert_true(log.contains("Action failed: rejected action"), log)
      | "invariant" | "invariant_rejected" | "both" | "short_reject" =>
        _h.assert_true(log.contains("Invariant failure at step 1"), log)
      end
      if (result.name == "step") or (result.name == "both") then
        _h.assert_true(log.contains("Step failure at step 2"), log)
      elseif result.name == "short_reject" then
        _h.assert_false(log.contains("Step failure"), log)
      end
    end
    _h.assert_array_eq[String](_FailedReplays.names(), names)
    _h.complete(true)
