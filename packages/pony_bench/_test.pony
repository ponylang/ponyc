use "pony_test"

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    test(_TestResultsMedian)
    test(_TestResultsStdDev)
    test(_TestWarmupIterations)
    test(_TestSampleTime)

class \nodoc\ iso _TestResultsMedian is UnitTest
  """
  The median is the sample in the middle, or the mean of the two in the middle.
  """
  fun name(): String => "pony_bench/_Results.median"

  fun apply(h: TestHelper) =>
    _check(h, 0, recover [] end)
    _check(h, 7, recover [7] end)
    _check(h, 15, recover [20; 10] end)
    _check(h, 20, recover [100; 10; 20] end)
    _check(h, 25, recover [30; 10; 100; 20] end)
    _check(h, 30, recover [30; 10; 100; 20; 40] end)
    _check(h, 35, recover [30; 10; 100; 20; 40; 200] end)

  fun _check(h: TestHelper, expected: F64, samples: Array[U64] iso) =>
    let size = samples.size()
    let results = _Results("", consume samples, 1, false)
    h.assert_eq[F64](expected, results.median(), size.string() + " samples")

class \nodoc\ iso _TestResultsStdDev is UnitTest
  """
  The standard deviation of the samples. Long samples that are close together
  have one too.
  """
  fun name(): String => "pony_bench/_Results.std_dev"

  fun apply(h: TestHelper) =>
    _check(h, 0, recover [] end)
    _check(h, 0, recover [7] end)
    _check(h, 0, recover [7; 7; 7] end)
    _check(h, 1, recover [1; 2; 3] end)
    _check(h, 10, recover [10; 20; 30] end)
    _check(h, 1, recover [2_000_000_001; 2_000_000_002; 2_000_000_003] end)
    _check(h, 0, recover [3_000_000_001; 3_000_000_001; 3_000_000_001] end)

  fun _check(h: TestHelper, expected: F64, samples: Array[U64] iso) =>
    let results = _Results("", consume samples, 1, false)
    let actual = results.std_dev()
    h.assert_true(
      (actual - expected).abs() < 0.000_001,
      "expected " + expected.string() + ", got " + actual.string())

class \nodoc\ iso _TestWarmupIterations is UnitTest
  """
  The warmup runs more and more iterations, but never more than
  `max_iterations`.
  """
  fun name(): String => "pony_bench/warmup_iterations"

  fun apply(h: TestHelper) =>
    for max in [as U64: 1; 2; 5; 7; 100; 1_234; 1_000_000_000].values() do
      // How long one iteration takes.
      for time in [as U64: 0; 1; 1_000; 50_000_000].values() do
        let bench =
          PonyBench(
            h.env,
            object tag is BenchmarkList
              fun tag benchmarks(bench: PonyBench) => None
            end)
        let runner = object tag is _Runner be apply() => None end
        let aggregator =
          _Aggregator(
            bench, runner, BenchConfig(where max_iterations' = max), false)
        let context: String =
          "max " + max.string() + ", time " + time.string()

        while true do
          let next =
            aggregator._calc_iterations(aggregator.iterations * time)
          match \exhaustive\ next
          | let n: U64 =>
            h.assert_true(n > aggregator.iterations, context)
            h.assert_true(n <= max, context + ": " + n.string())
            aggregator.iterations = n
            if n > max then break end
          | None => break
          end
        end
      end
    end
