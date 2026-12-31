use "files"

primitive \nodoc\ _StaleOnly
primitive \nodoc\ _StaleThenPass
primitive \nodoc\ _StaleThenFail
type _StaleCase is (_StaleOnly | _StaleThenPass | _StaleThenFail)

class \nodoc\ iso _StaleRegressionTest is UnitTest
  """
  The runner loads all choices before replay. Check the files too,
  since replay can still fail after the runner deletes the input.
  """
  let _case: _StaleCase
  var _dir: (FilePath | None) = None

  new iso create(outcome: _StaleCase) => _case = outcome

  fun name(): String =>
    "regression/integration/stale/" +
      match \exhaustive\ _case
      | _StaleOnly => "single"
      | _StaleThenPass => "clear"
      | _StaleThenFail => "retain"
      end

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    for prop in _StaleInputs.names().values() do
      _RegressionDb.save(dir, prop, _StaleInputs.first(prop), h)
      if _case isnt _StaleOnly then
        _RegressionDb.save_indexed(
          dir, prop, 2, _StaleInputs.second(prop, _case is _StaleThenFail), h)
      end
    end
    let vars: Array[String] val = ["PONYTEST_DB_DIR=" + dir.path]
    let env =
      Env.create(
        h.env.root,
        h.env.input,
        h.env.out,
        h.env.err,
        recover val ["test"] end,
        vars,
        {(code: I32) => None })
    h.long_test(10_000_000_000)
    PonyTest(env, _StaleInputs, _StaleReporter(h, _case))

  fun ref tear_down(h: TestHelper) =>
    match _dir
    | let dir: FilePath =>
      for prop in _StaleInputs.names().values() do
        let saved = _RegressionDb.load(dir, prop, h)
        if _case is _StaleThenFail then
          h.assert_eq[USize](2, saved.size(), prop)
          try
            h.assert_true(
              _ChoiceSeqEq(_StaleInputs.first(prop), saved(0)?), prop)
            h.assert_true(
              _ChoiceSeqEq(_StaleInputs.second(prop, true), saved(1)?), prop)
          else
            h.fail("Missing saved inputs for " + prop)
          end
        else
          h.assert_eq[USize](0, saved.size(), prop)
        end
      end
      dir.remove()
    end

primitive \nodoc\ _StaleInputs is TestList
  fun names(): Array[String] val =>
    ["mismatch"; "error"; "steps"; "rejected"]

  fun tag tests(test: PonyTest) =>
    test.property(_StaleNumber("mismatch"))
    test.property(_StaleNumber("error"))
    test.stateful_property(_StaleStep("steps"))
    test.stateful_property(_StaleStep("rejected"))

  fun first(prop: String): Array[_Choice val] val =>
    match prop
    | "error" => [_IntChoice(10, 1, 100, 1)]
    | "rejected" => [_IntChoice(1, 1, 1, 1); _IntChoice(10, 1, 100, 1)]
    else
      // The generator and the step count both expect an integer.
      [_BoolChoice(true)]
    end

  fun second(prop: String, fails: Bool): Array[_Choice val] val =>
    let x = _IntChoice(if fails then 20 else 25 end, 1, 100, 1)
    if (prop == "steps") or (prop == "rejected") then
      [_IntChoice(1, 1, 1, 1); x]
    else
      [x]
    end

class \nodoc\ iso _StaleNumber is Property[U8]
  let _name: String

  new iso create(name': String) => _name = name'
  fun name(): String => _name
  fun params(): PropertyParams => PropertyParams(0, 42)

  fun gen(): Generator[U8] =>
    if _name == "mismatch" then return Generators.u8(1, 100) end
    Generator[U8](
      object is GenObj[U8]
        fun generate(rnd: Randomness): U8 ? =>
          let x = rnd.u8(1, 100)
          if x == 10 then error end
          x
      end)

  fun ref property(x: U8, h: PropertyHelper) =>
    h.log("visit " + x.string())
    if x == 20 then h.fail("second input") end

class \nodoc\ iso _StaleStep is StatefulProperty[USize, USize, _NoOp]
  let _name: String

  new iso create(name': String) => _name = name'
  fun name(): String => _name
  fun params(): PropertyParams => PropertyParams(0, 42)
  fun initial_sut(): USize => 0
  fun initial_model(): USize => 0
  fun max_steps(): USize => 1

  fun ref step(
    ctx: StatefulContext[USize, USize],
    rnd: Randomness,
    h: PropertyHelper)
    : StepResult[_NoOp]
  =>
    let x = rnd.u8(1, 100)
    if x == 10 then return StepReject end
    h.log("visit " + x.string())
    if x == 20 then return StepFail end
    _NoOp

actor \nodoc\ _StaleReporter is TestReporter
  let _h: TestHelper
  let _case: _StaleCase

  new create(h: TestHelper, outcome: _StaleCase) =>
    _h = h
    _case = outcome

  be test_started(name: String) => None
  be test_complete(result: TestResult) => None

  be testing_complete(results: Array[TestResult] val) =>
    let passes = _case isnt _StaleThenFail
    let names = _StaleInputs.names()
    _h.assert_eq[USize](names.size(), results.size())
    for (i, result) in results.pairs() do
      let log: String = result.name + "\n" + "\n".join(result.log.values())
      try _h.assert_eq[String](names(i)?, result.name) end
      _h.assert_eq[Bool](passes, result.passed, log)
      _h.assert_eq[USize](1, log.count("Skipping stale regression"), log)
      _h.assert_eq[Bool](
        passes, log.contains("clearing stored regressions"), log)
      if _case is _StaleOnly then
        _h.assert_false(log.contains("visit "), log)
        continue
      end
      _h.assert_eq[USize](1, log.count("visit "), log)
      let visit = if passes then "visit 25" else "visit 20" end
      _h.assert_true(log.contains(visit), log)
      if _case is _StaleThenFail then
        _h.assert_true(log.contains("Stored regression still fails"), log)
      end
    end
    _h.complete(true)
