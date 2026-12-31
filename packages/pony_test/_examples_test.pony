use "files"

primitive \nodoc\ _FixedInputTests is TestList
  fun tag tests(test: PonyTest) =>
    test(_FixedOrder)
    test(_FixedCases)
    test(_FixedReplay(_FixedPass))
    test(_FixedReplay(_FixedFail))
    test(_FixedReplay(_SavedFail))

class \nodoc\ iso _FixedOrder is UnitTest
  fun name(): String => "property/fixed_inputs/order"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    let list =
      object tag is TestList
        fun tag tests(test: PonyTest) =>
          for seed in [as U64: 0; 42].values() do
            for count in [as USize: 0; 1; 5].values() do
              let p = PropertyParams(count, seed where regression_db' = false)
              let id: String = seed.string() + "/" + count.string()
              test.property(_FixedBytes(p), id + "/baseline")
              test.property(
                _FixedBytes(p), id + "/empty", recover iso Array[U8] end)
              test.property(
                _FixedBytes(p),
                id + "/sync",
                recover iso [as U8: 255; 0; 255; 101] end)
              test.property(
                _FixedBytes(p, true),
                id + "/async",
                recover iso [as U8: 255; 0; 255; 101] end)
            end
          end
      end
    PonyTest(_TestEnv(h, ["test"]), list, _FixedOrderReporter(h))

class \nodoc\ iso _FixedBytes is Property[U8]
  let _params: PropertyParams
  let _async: Bool

  new iso create(p: PropertyParams, use_async: Bool = false) =>
    _params = p
    _async = use_async

  fun name(): String => "bytes"
  fun params(): PropertyParams => _params
  fun gen(): Generator[U8] => Generators.u8(1, 100)

  fun ref property(x: U8, h: PropertyHelper) =>
    h.log("visit " + x.string())
    if _async then
      h.long_test(5_000_000_000)
      h.complete(true)
    end

primitive \nodoc\ _Visits
  fun apply(result: TestResult): Array[String] =>
    let visits = Array[String]
    for msg in result.log.values() do
      if msg.at("visit") then visits.push(msg) end
    end
    visits

actor \nodoc\ _FixedOrderReporter is TestReporter
  let _h: TestHelper
  var _events: USize = 0

  new create(h: TestHelper) => _h = h

  be test_started(name: String) => None
  be test_complete(result: TestResult) => _events = _events + 1

  be testing_complete(results: Array[TestResult] val) =>
    _h.assert_eq[USize](24, _events)
    _h.assert_eq[USize](24, results.size())
    let it = results.values()
    try
      for seed in [as U64: 0; 42].values() do
        for count in [as USize: 0; 1; 5].values() do
          let id: String = seed.string() + "/" + count.string()
          let baseline = _check(it.next()?, id + "/baseline")
          _h.assert_eq[USize](count, baseline.size(), id)
          _h.assert_array_eq[String](
            baseline, _check(it.next()?, id + "/empty"), id)
          let expected = ["visit 255"; "visit 0"; "visit 255"; "visit 101"]
          expected.append(baseline)
          for mode in ["/sync"; "/async"].values() do
            _h.assert_array_eq[String](
              expected, _check(it.next()?, id + mode), id + mode)
          end
        end
      end
    else
      _h.fail("Missing result for a fixed input run")
    end
    _h.complete(true)

  fun _check(result: TestResult, name: String): Array[String] =>
    _h.assert_eq[String](name, result.name)
    _h.assert_true(result.passed, "\n".join(result.log.values()))
    _Visits(result)

class \nodoc\ iso _FixedCases is UnitTest
  fun name(): String => "property/fixed_inputs/outcomes"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)
    PonyTest(_TestEnv(h, ["test"; "--verbose"]), _FixedList, _FixedResults(h))

primitive \nodoc\ _FixedList is TestList
  fun tag tests(test: PonyTest) =>
    test(_FixedQueue(false))
    test(_FixedQueue(true))
    test.property(_FixedPair
      where fixed_inputs = recover iso [as (U8, U8): (1, 2); (3, 4)] end)
    test.property(_FixedBatch
      where fixed_inputs = recover iso
        let batch = Array[_BatchEntry]
        batch
          .> push(_BatchEntry("first", batch))
          .> push(_BatchEntry("second", batch))
      end)
    test.property(_FixedStrings
      where fixed_inputs = recover iso
        [as String iso: "one".clone(); "two".clone()]
      end)
    test(_FirstThrow)
    test.property(_MutableFixed
      where fixed_inputs = recover iso [as Array[U8]: [as U8: 3; 4]] end)
    let modes =
      [ "assert"; "throw"; "async_throw"; "complete"; "action"
        "callback"; "timeout"]
    for mode in modes.values() do
      test.property(_FixedOutcome(mode)
        where fixed_inputs = recover iso [as U8: 1; 2; 3; 4] end)
    end
    for count in [as USize: 0; 1].values() do
      for async in [false; true].values() do
        test.property(_NoRandomInput(count, async)
          where fixed_inputs = recover iso [as U8: 1; 2] end)
      end
    end
    test.property(_FixedStatistics
      where fixed_inputs = recover iso [as U8: 1; 2] end)
    test.property(_TargetNaN(false))

actor \nodoc\ _FixedResults is TestReporter
  let _h: TestHelper
  var _events: USize = 0

  new create(h: TestHelper) => _h = h

  be test_started(name: String) => None
  be test_complete(result: TestResult) => _events = _events + 1

  be testing_complete(results: Array[TestResult] val) =>
    _h.assert_eq[USize](20, _events)
    _h.assert_eq[USize](20, results.size())
    let it = results.values()
    try
      for mode in ["sync"; "async"].values() do
        _check(
          it.next()?,
          mode,
          ["visit 1"; "visit 2"; "visit 34"; "visit 567"; "visit 8910"])
      end
      _check(it.next()?, "pair", ["visit 12"; "visit 34"])
      _check(
        it.next()?,
        "batch",
        ["visit first"; "visit batch 2"; "visit second"],
        ["Property failed for fixed input 2: second"])
      _check(
        it.next()?,
        "strings",
        ["visit one"; "visit two"],
        ["Property failed for fixed input 2: <identity:"])
      _check(it.next()?, "first", ["visit 1"], ["fixed input 1: 1"])
      _check(it.next()?, "mutable", ["visit 3"], ["fixed input 1: [3 4]"])
      let first: Array[String] val = ["visit 1"; "visit 2"; "visit 3"]
      let failure = "Property failed for fixed input 3: 3"
      _check(it.next()?, "assert", first, [failure; "third input"])
      for mode in ["throw"; "async_throw"; "complete"].values() do
        _check(it.next()?, mode, first, [failure])
      end
      _check(it.next()?, "action", first, [failure; "Action failed: last"])
      _check(
        it.next()?,
        "callback",
        [ "visit 1"; "visit 2"; "visit 3"; "visit callback"
          "visit 4"; "visit 42"])
      _check(
        it.next()?,
        "timeout",
        first,
        [ failure; "Test timed out without completing"
          "Property action never completed: last"])
      let two: Array[String] val = ["visit 1"; "visit 2"]
      for mode in ["sync"; "async"].values() do
        _check(it.next()?, "empty/" + mode + "/0", two)
      end
      for mode in ["sync"; "async"].values() do
        _check(
          it.next()?,
          "empty/" + mode + "/1",
          two,
          ["Unable to generate samples"; "(sample: 0)"])
      end
      let stats = it.next()?
      _check(stats, "stats", ["visit 1"; "visit 2"; "visit 42"; "visit 42"])
      let log: String = "\n".join(stats.log.values())
      _h.assert_false(log.contains("fixed label"), log)
      for label in ["draw"; "column"; "covered"].values() do
        _h.assert_true(log.contains("100.0% " + label + " (2/2)"), log)
      end
      let nan = it.next()?
      _h.assert_false(nan.passed)
      _h.assert_true("\n".join(nan.log.values()).contains("NaN score"))
    else
      _h.fail("Missing fixed input result")
    end
    _h.complete(true)

  fun _check(
    result: TestResult,
    name: String,
    visits: Array[String] val,
    errors: Array[String] val = recover val Array[String] end)
  =>
    let log: String = result.name + "\n" + "\n".join(result.log.values())
    _h.assert_eq[String](name, result.name)
    _h.assert_eq[Bool](errors.size() == 0, result.passed, log)
    _h.assert_array_eq[String](visits, _Visits(result), log)
    for msg in errors.values() do
      _h.assert_eq[USize](1, log.count(msg), log)
    end
    _h.assert_false(log.contains("shrinks"), log)
    _h.assert_eq[Bool](name == "timeout", log.contains("timed out"), log)

class \nodoc\ iso _FixedQueue is UnitTest
  let _async: Bool

  new iso create(use_async: Bool) => _async = use_async
  fun name(): String => if _async then "async" else "sync" end

  fun apply(h: TestHelper) ? =>
    let p = PropertyParams(0, 42 where regression_db' = false)
    let g = recover val Generators.u8() end
    let one = h.for_all[U8](g, p)
    let async = _async
    let callback = _FixedCallback
    for n in [as U8: 1; 2].values() do
      one({(x, ph) =>
        ph.log("visit " + x.string())
        if async then
          ph.long_test(2_000_000_000)
          ph.expect_action("ready")
          callback.finish(ph)
        end
      } where fixed_inputs = recover iso [n] end)?
    end
    h.for_all2[U8, U8](g, g, p)(
      {(x, y, ph) => ph.log("visit " + x.string() + y.string()) }
      where fixed_inputs = recover iso [as (U8, U8): (3, 4)] end)?
    h.for_all3[U8, U8, U8](g, g, g, p)(
      {(x, y, z, ph) =>
        ph.log("visit " + x.string() + y.string() + z.string())
      }
      where fixed_inputs = recover iso [as (U8, U8, U8): (5, 6, 7)] end)?
    h.for_all4[U8, U8, U8, U8](g, g, g, g, p)({(w, x, y, z, ph) =>
      ph.log("visit " + w.string() + x.string() + y.string() + z.string())
    } where fixed_inputs = recover iso [as (U8, U8, U8, U8): (8, 9, 1, 0)] end)?

actor \nodoc\ _FixedCallback
  var _first: (PropertyHelper | None) = None

  be finish(h: PropertyHelper) =>
    match _first
    | let old: PropertyHelper => old.fail("stale queued failure")
    else
      _first = h
    end
    h.complete_action("ready")

class \nodoc\ iso _FixedPair is Property2[U8, U8]
  fun name(): String => "pair"

  fun params(): PropertyParams =>
    PropertyParams(0, 42 where regression_db' = false)

  fun gen1(): Generator[U8] => Generators.u8()
  fun gen2(): Generator[U8] => Generators.u8()

  fun ref property2(x: U8, y: U8, h: PropertyHelper) =>
    h.log("visit " + x.string() + y.string())

class \nodoc\ _BatchEntry is Stringable
  let label: String
  let batch: Array[_BatchEntry]

  new create(name: String, group: Array[_BatchEntry]) =>
    label = name
    batch = group

  fun string(): String => label

class \nodoc\ iso _FixedBatch is Property[_BatchEntry]
  fun name(): String => "batch"

  fun params(): PropertyParams =>
    PropertyParams(0, 42 where regression_db' = false)

  fun gen(): Generator[_BatchEntry] =>
    Generator[_BatchEntry](
      object is GenObj[_BatchEntry]
        fun generate(rnd: Randomness): _BatchEntry^ =>
          _BatchEntry("random", Array[_BatchEntry])
      end)

  fun ref property(x: _BatchEntry, h: PropertyHelper) =>
    h.log("visit " + x.label)
    if x.label == "first" then
      h.log("visit batch " + x.batch.size().string())
      x.batch.clear()
    end
    if x.label == "second" then h.fail("second entry") end

class \nodoc\ iso _FixedStrings is Property[String iso]
  fun name(): String => "strings"

  fun params(): PropertyParams =>
    PropertyParams(0, 42 where regression_db' = false)

  fun gen(): Generator[String iso] =>
    Generators.repeatedly[String iso]({() => "random".clone() })

  fun ref property(x: String iso, h: PropertyHelper) =>
    let label: String = consume x
    h.log("visit " + label)
    if label == "two" then h.fail("second string") end

class \nodoc\ iso _FirstThrow is UnitTest
  fun name(): String => "first"

  fun apply(h: TestHelper) ? =>
    let p = PropertyParams(1, 42 where regression_db' = false)
    let one = h.for_all[U8](recover val Generators.u8() end, p)
    one({(x, ph) ? => ph.log("visit " + x.string()); error }
      where fixed_inputs = recover iso [as U8: 1; 2] end)?
    one({(x, ph) => ph.log("visit unexpected") })?

class \nodoc\ iso _MutableFixed is Property[Array[U8]]
  fun name(): String => "mutable"

  fun params(): PropertyParams =>
    PropertyParams(1, 42 where regression_db' = false)

  fun gen(): Generator[Array[U8]] =>
    Generators.seq_of[U8, Array[U8]](Generators.u8())

  fun ref property(xs: Array[U8], h: PropertyHelper) ? =>
    h.log("visit " + xs(0)?.string())
    xs.clear()
    error

class \nodoc\ iso _FixedOutcome is Property[U8]
  let _mode: String
  var _first: (PropertyHelper | None) = None

  new iso create(mode: String) => _mode = mode
  fun name(): String => _mode
  fun gen(): Generator[U8] => Generators.unit[U8](42)

  fun params(): PropertyParams =>
    PropertyParams(
      1, 42
      where regression_db' = false, max_distinct_failures' = 3)

  fun ref property(x: U8, h: PropertyHelper) ? =>
    h.log("visit " + x.string())
    if x == 1 then _first = h end
    if x != 3 then return end
    match _mode
    | "assert" => h.fail("third input")
    | "throw" => error
    | "async_throw" =>
      h.long_test(2_000_000_000)
      h.expect_action("last")
      error
    | "complete" =>
      h.long_test(2_000_000_000)
      h.complete(false)
    else
      h.long_test(if _mode == "timeout" then 500_000_000 else 2_000_000_000 end)
      h.expect_action("first")
      h.expect_action("last")
      h.complete_action("first")
      if _mode == "action" then
        h.fail_action("last")
      elseif _mode == "callback" then
        let old = _first as PropertyHelper
        old.fail("stale failure")
        old.complete(false)
        _FinishFixed(h)
      end
    end

actor \nodoc\ _FinishFixed
  new create(h: PropertyHelper) =>
    h.log("visit callback")
    h.complete_action("last")

class \nodoc\ iso _NoRandomInput is Property[U8]
  let _count: USize
  let _async: Bool

  new iso create(count: USize, use_async: Bool) =>
    _count = count
    _async = use_async

  fun name(): String =>
    "empty/" + if _async then "async/" else "sync/" end + _count.string()

  fun params(): PropertyParams =>
    PropertyParams(_count, 42, 0, 0 where regression_db' = false)

  fun gen(): Generator[U8] =>
    Generator[U8](
      object is GenObj[U8]
        fun generate(rnd: Randomness): U8 ? => error
      end)

  fun ref property(x: U8, h: PropertyHelper) =>
    h.log("visit " + x.string())
    if _async then
      h.long_test(2_000_000_000)
      h.complete(true)
    end

class \nodoc\ iso _FixedStatistics is Property[U8]
  fun name(): String => "stats"

  fun params(): PropertyParams =>
    PropertyParams(2, 42 where regression_db' = false)

  fun gen(): Generator[U8] => Generators.unit[U8](42)

  fun ref property(x: U8, h: PropertyHelper) =>
    h.log("visit " + x.string())
    if x == 42 then
      h.classify("draw")
      h.tabulate("table", "column")
      h.cover(true, "covered", 100)
    else
      if x == 2 then h.long_test(2_000_000_000) end
      h.classify("fixed label")
      h.tabulate("table", "fixed label")
      h.cover(false, "fixed label", 100)
      h.target(F64(0) / F64(0))
    end

primitive \nodoc\ _FixedPass is TestList
  fun tag tests(test: PonyTest) =>
    test.property(_FixedStored(_FixedPass)
      where fixed_inputs = recover iso [as U8: 101; 102] end)

primitive \nodoc\ _FixedFail is TestList
  fun tag tests(test: PonyTest) =>
    test.property(_FixedStored(_FixedFail)
      where fixed_inputs = recover iso [as U8: 101; 102] end)

primitive \nodoc\ _SavedFail is TestList
  fun tag tests(test: PonyTest) =>
    test.property(_FixedStored(_SavedFail)
      where fixed_inputs = recover iso [as U8: 101; 102] end)

type _FixedReplayCase is (_FixedPass | _FixedFail | _SavedFail)

class \nodoc\ iso _FixedStored is Property[U8]
  let _case: _FixedReplayCase

  new iso create(outcome: _FixedReplayCase) => _case = outcome
  fun name(): String => "stored"
  fun params(): PropertyParams => PropertyParams(1, 42)
  fun gen(): Generator[U8] => Generators.u8(1, 100)

  fun ref property(x: U8, h: PropertyHelper) ? =>
    h.log("visit " + x.string())
    h.long_test(2_000_000_000)
    if (_case is _SavedFail) and (x == 20) then
      h.fail("saved failure")
    elseif _case is _FixedFail then
      if x == 101 then
        // PonyTest must keep this entry if the next fixed input fails.
        let dir = _RegressionDb.resolve_dir(h.env) as FilePath
        let choices: Array[_Choice val] val = [_IntChoice(30, 1, 100, 1)]
        _RegressionDb.save(dir, name(), choices, h)
      elseif x == 102 then
        h.fail("fixed failure")
      end
    end
    h.complete(true)

class \nodoc\ iso _FixedReplay is UnitTest
  let _case: _FixedReplayCase
  var _dir: (FilePath | None) = None

  new iso create(outcome: _FixedReplayCase) => _case = outcome

  fun name(): String =>
    "property/fixed_inputs/replay/" +
      match \exhaustive\ _case
      | _FixedPass => "pass"
      | _FixedFail => "fixed_failure"
      | _SavedFail => "stored_failure"
      end

  fun ref apply(h: TestHelper) ? =>
    let dir = _TempDir(h.env)?
    _dir = dir
    let first: Array[_Choice val] val = [_IntChoice(10, 1, 100, 1)]
    let second: Array[_Choice val] val = [_IntChoice(20, 1, 100, 1)]
    _RegressionDb.save(dir, "stored", first, h)
    _RegressionDb.save_indexed(dir, "stored", 2, second, h)
    h.long_test(10_000_000_000)
    let reporter =
      match \exhaustive\ _case
      | _FixedPass =>
        _SampleReporter(
          h,
          ["visit 10"; "visit 20"; "visit 101"; "visit 102"; "visit 91"])
      | _FixedFail =>
        _SampleReporter(
          h,
          ["visit 10"; "visit 20"; "visit 101"; "visit 102"],
          ["fixed failure"; "Property failed for fixed input 2: 102"])
      | _SavedFail =>
        _SampleReporter(
          h,
          ["visit 10"; "visit 20"],
          ["saved failure"; "Stored regression still fails"])
      end
    PonyTest(_SampleEnv(h, dir), _case, reporter)

  fun ref tear_down(h: TestHelper) =>
    match _dir
    | let dir: FilePath =>
      let saved = _RegressionDb.load(dir, "stored", h)
      let expected: Array[I128] val =
        match \exhaustive\ _case
        | _FixedPass => recover val Array[I128] end
        | _FixedFail => [as I128: 30]
        | _SavedFail => [as I128: 10; 20]
        end
      h.assert_eq[USize](expected.size(), saved.size())
      try
        for (i, value) in expected.pairs() do
          h.assert_eq[I128](value, (saved(i)?(0)? as _IntChoice).value)
        end
      else
        h.fail("Missing saved input")
      end
      dir.remove()
    end
