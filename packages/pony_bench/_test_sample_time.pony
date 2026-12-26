use "collections"
use "pony_test"
use "time"

class \nodoc\ iso _TestSampleTime is UnitTest
  """
  The samples of a synchronous benchmark are in nanoseconds.
  """
  fun name(): String => "pony_bench/sample_time"

  fun apply(h: TestHelper) =>
    h.long_test(30_000_000_000)
    let check = _TestSampleTimeCheck(h)
    let env =
      Env(
        h.env.root,
        h.env.input,
        check,
        h.env.err,
        ["bench"; "-csv"],
        [],
        {(code) => h.fail("exit code " + code.string()) })
    let bench =
      PonyBench(
        env,
        object tag is BenchmarkList
          fun tag benchmarks(bench: PonyBench) => None
        end)
    bench(_TestSampleTimeBench("wait", check))

class \nodoc\ iso _TestSampleTimeBench is MicroBenchmark
  """
  Waits for a millisecond in each iteration. It measures the wait from the
  inside and from the outside, so the time that `pony_bench` measures is between
  the two.
  """
  let _name: String
  let _check: (_TestSampleTimeCheck | None)
  var _outer_start: U64 = 0
  var _inner: U64 = 0

  new iso create(name': String, check: (_TestSampleTimeCheck | None)) =>
    _name = name'
    _check = check

  fun name(): String => _name

  fun config(): BenchConfig =>
    BenchConfig(where samples' = 10, max_iterations' = 1)

  fun overhead(): MicroBenchmark^ => _TestSampleTimeBench("overhead", None)

  fun ref before_iteration() =>
    _outer_start = Time.nanos()

  fun ref apply() =>
    let start = Time.nanos()
    repeat _inner = Time.nanos() - start until _inner >= 1_000_000 end

  fun ref after_iteration() =>
    let outer = Time.nanos() - _outer_start
    match _check
    | let c: _TestSampleTimeCheck => c.expect(_inner, outer)
    end

actor \nodoc\ _TestSampleTimeCheck is OutStream
  let _h: TestHelper
  embed _inner: Array[U64] = Array[U64]
  embed _outer: Array[U64] = Array[U64]

  new create(h: TestHelper) =>
    _h = h

  be expect(inner: U64, outer: U64) =>
    _inner.push(inner)
    _outer.push(outer)

  be print(data: ByteSeq) =>
    let line =
      match \exhaustive\ data
      | let s: String => s
      | let a: Array[U8] val => String.from_array(a)
      end
    let fields: Array[String] ref = line.split_by(",")
    try
      if fields(0)? == "wait" then
        fields.shift()?
        _compare(fields)?
        _h.complete(true)
      end
    else
      _h.fail("unexpected output: " + line)
      _h.complete(false)
    end

  fun ref _compare(measured: Array[String] ref) ? =>
    """
    `pony_bench` sorts the samples. If each one is between its two limits,
    that's also the case if the limits are sorted. The first run isn't a sample.
    """
    _inner.shift()?
    _outer.shift()?
    Sort[Array[U64], U64](_inner)
    Sort[Array[U64], U64](_outer)
    _h.assert_eq[USize](_inner.size(), measured.size())
    for (i, field) in measured.pairs() do
      let nanos = field.u64()?
      _h.assert_true(
        (nanos >= _inner(i)?) and (nanos <= _outer(i)?),
        nanos.string() + " isn't between " + _inner(i)?.string() + " and " +
          _outer(i)?.string())
    end

  be write(data: ByteSeq) => None
  be printv(data: ByteSeqIter) => None
  be writev(data: ByteSeqIter) => None
  be flush() => None
