use "pony_test"

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    test(_TestResultsMedian)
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
