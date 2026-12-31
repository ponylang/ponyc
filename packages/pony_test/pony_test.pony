"""
# PonyTest package

The PonyTest package provides a unit testing framework. It is designed to be as
simple as possible to use, both for the unit test writer and the user running
the tests.

Each unit test is a class, with a single test function. By default tests run
concurrently, up to the number of scheduler threads. Tests beyond that limit
are queued and started as earlier tests complete.

Each test run is provided with a helper object. This provides logging and
assertion functions. By default log messages are only shown for tests that
fail.

When any assertion function fails the test is counted as a fail. However, tests
can also indicate failure by raising an error in the test function.

## Example program

To use PonyTest simply write a class for each test and a TestList type that
tells the PonyTest object about the tests. Typically the TestList will be Main
for the package.

The following is a complete program with 2 trivial tests.

```pony
use "pony_test"

actor Main is TestList
  new create(env: Env) =>
    PonyTest(env, this)

  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_TestAdd)
    test(_TestSub)

class iso _TestAdd is UnitTest
  fun name():String => "addition"

  fun apply(h: TestHelper) =>
    h.assert_eq[U32](4, 2 + 2)

class iso _TestSub is UnitTest
  fun name():String => "subtraction"

  fun apply(h: TestHelper) =>
    h.assert_eq[U32](2, 4 - 2)
```

The make() constructor is not needed for this example. However, it allows for
easy aggregation of tests (see below) so it is recommended that all test Mains
provide it.

Main.create() is called only for program invocations on the current package.
Main.make() is called during aggregation. If so desired extra code can be added
to either of these constructors to perform additional tasks.

## Test names

Tests are identified by names, which are used when printing test results and on
the command line to select which tests to run. These names are independent of
the names of the test classes in the Pony source code.

Arbitrary strings can be used for these names, but for large projects it is
strongly recommended to use a hierarchical naming scheme to make it easier to
select groups of tests.

You can skip any tests whose names start with a given string by using the
`--exclude=[prefix]` command line option.

You can run only tests whose names start with a given string by using the
`--only=[prefix]` command line option.

## Aggregation

Often it is desirable to run a collection of unit tests from multiple different
source files. For example, if several packages within a bundle each have their
own unit tests it may be useful to run all tests for the bundle together.

This can be achieved by writing an aggregate test list class, which calls the
list function for each package. The following is an example that aggregates the
tests from packages `foo` and `bar`.

```pony
use "pony_test"
use bar = "bar"
use foo = "foo"

actor Main is TestList
  new create(env: Env) =>
    PonyTest(env, this)

  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    bar.Main.make().tests(test)
    foo.Main.make().tests(test)
```

Aggregate test classes may themselves be aggregated. Every test list class may
contain any combination of its own tests and aggregated lists.

## Long tests

Simple tests run within a single function. When that function exits, either
returning or raising an error, the test is complete. This is not viable for
tests that need to use actors.

Call `TestHelper.long_test` in `UnitTest.apply` to let the test continue after
`apply` returns. Pass a timeout in nanoseconds. PonyTest starts the timer
after `apply` returns. If the timer expires before the test finishes,
PonyTest reports a failure.

Call `TestHelper.complete(true)` when the test succeeds. A failed assertion
still fails the test. Call `TestHelper.complete(false)` to fail the test
immediately.

PonyTest can finish a long test automatically when the last expected
action or the last registered property finishes. It waits for both the
actions you register with `TestHelper.expect_action` and the properties
you register with `for_all`. The unit test timeout covers both.

When you call `TestHelper.complete(true)`, PonyTest stops waiting for
unit actions and ignores later calls to `TestHelper.expect_action`.
All registered properties must still pass before the test can pass.
Use `PropertyHelper.complete` to finish a single async sample.

If the unit test has no timeout, each property can set its own timeout with
`PropertyHelper.long_test`. A queued property can continue in async mode.
If it waits for an action without a timeout, PonyTest starts a timer with
that property's `PropertyParams.timeout`.

On a timeout the timed_out() function is called on the unit test object. This
should perform whatever test specific tidy up is required to allow the program
to exit. There is no need to call complete() if a timeout occurs, although it
is not an error to do so.

Allow enough time for all registered properties to finish. A longer timeout
does not delay a successful test.

Timeouts should not be used as the standard method of detecting if a test has
failed.

## Exclusion groups

By default tests run concurrently, up to the number of scheduler threads.
This may be a problem for some tests, eg if they manipulate an external file
or use a system resource. To fix this issue any number of tests may be put
into an exclusion group.

No tests that are in the same exclusion group will be run concurrently.

Exclusion groups are identified by name, arbitrary strings may be used.
Multiple exclusion groups may be used and tests in different groups may run
concurrently. Tests that do not specify an exclusion group may be run
concurrently with any other tests.

The command line option "--sequential" prevents any tests from running
concurrently, regardless of exclusion groups. This is intended for debugging
rather than standard use.

## Labels

Test can have label. Labels are used to filter which tests are run, by setting
command line argument `--label=[some custom label]`. It can be used to separate
unit tests from integration tests.

By default label is empty. You can set it up by overriding `label(): String`
method in unit test.

```pony
use "pony_test"

class iso _I8AddTest is UnitTest
  fun name(): String => "_I8AddTest"
  fun label(): String => "simple"
  fun apply(h: TestHelper) =>
    h.assert_eq[I8](1, 1)

```

## Shuffle

By default tests are dispatched in registration order. The `--shuffle` option
randomizes the order, which helps detect hidden dependencies between tests. A
test that only passes because another test ran first will eventually fail under
shuffled ordering.

Use `--shuffle` to generate a random seed, or `--shuffle=SEED` to use a
specific U64 seed for reproducibility. When shuffle is active, the seed is
printed before any test output:

```
Test seed: 8675309
```

To reproduce a failure, pass the seed back: `--shuffle=8675309`. The same seed
always produces the same test ordering.

For CI environments that need sequential execution, `--sequential --shuffle` is
the recommended combination: you get stable runs without resource contention,
and each run uses a different seed so test coupling surfaces over time.

`--list --shuffle=SEED` prints the test names in the shuffled order that the
given seed would produce.

## Property-Based Testing

PonyTest includes property-based testing. A property test generates random
inputs and verifies that a property holds for all of them. When a generated
input fails and the generator recorded choices, PonyTest searches for a
smaller input that reproduces the failure.

### Standalone property

Define a class that implements `Property[T]` and register it:

```pony
use "pony_test"

class iso _ListReverseProperty is Property[Array[USize]]
  fun name(): String => "list/reverse"

  fun gen(): Generator[Array[USize]] =>
    Generators.seq_of[USize, Array[USize]](Generators.usize())

  fun ref property(arg1: Array[USize], h: PropertyHelper) =>
    h.assert_array_eq[USize](arg1, arg1.reverse().reverse())
```

Register it in your test list:

```pony
fun tag tests(test: PonyTest) =>
  test.property(_ListReverseProperty)
```

### Inline property

For quick one-off checks, use `for_all` directly from a `UnitTest`:

```pony
class iso _MyTest is UnitTest
  fun name(): String => "my_test"

  fun apply(h: TestHelper) ? =>
    h.for_all[U8](recover Generators.u8() end)(
      {(u, h) => h.assert_true(u <= U8.max_value()) })?
```

### Multi-argument properties

`Property2[T1, T2]`, `Property3[T1, T2, T3]`, and
`Property4[T1, T2, T3, T4]` test properties with multiple generated
arguments. Corresponding `for_all2`, `for_all3`, and `for_all4` methods
are available on `TestHelper`.

### Fixed inputs

Use `fixed_inputs` when a property must check specific values on every
run. For example, check the empty list, a single element and a list
with a repeated value before generating random lists.

```pony
fun tag tests(test: PonyTest) =>
  test.property(_ListReverseProperty
    where fixed_inputs = recover iso
      [as Array[USize]: Array[USize]; [as USize: 1]; [as USize: 2; 1; 2]]
    end)
```

For inline properties, pass the inputs with the function. Supply one
tuple per call when the property takes several arguments.

```pony
let bytes = recover val Generators.u8() end
h.for_all2[U8, U8](bytes, bytes)(
  {(x, y, ph) => ph.assert_eq[U8](x.min(y), y.min(x)) }
  where fixed_inputs = recover iso [as (U8, U8): (0, 255); (42, 42)] end)?
```

PonyTest consumes the isolated array and can empty it. Keep any data
the property needs to inspect separate from this array. Mutable inputs
can share state, so a change to one input can affect a later call.

PonyTest replays saved failures first. It then checks each fixed input
in order, including duplicates and values outside the generator's range.
Finally, it generates the full number of random samples. Set
`num_samples` to zero to skip random generation.

The first failing fixed input stops the test, even in multi-failure mode.
PonyTest reports the position (starting at 1) and shows the value when
possible. Otherwise it shows the input's identity. PonyTest does not
shrink or save fixed inputs. Only generated samples contribute to
statistics, coverage and targeting.

### Stateful properties

`StatefulProperty[S, M, Cmd]` tests stateful systems by generating
sequences of commands, checking an invariant after each step, and
running a final check. Register with `test.stateful_property()`.

### Classification

Property tests can collect distribution statistics to verify that
generated inputs cover the intended range. Call `h.classify(label)`
to tag each sample, `h.tabulate(heading, label)` for cross-tabulation,
or `h.cover(condition, label, min_pct)` to require that at least
`min_pct` percent of samples satisfy a condition. Statistics print
after all samples run.

### Regression persistence

For a named property, PonyTest saves the choices that produced a
failing input in `.ponytest/` by default. It needs at least one
recorded choice. Inline properties have no name and skip persistence.

On the next run, PonyTest replays saved inputs first. If a replay
fails, PonyTest stops testing that property and keeps all its saved
inputs. This includes failures during an incomplete stateful replay.
PonyTest skips a stale input only if no check failed. It clears the
files after the last replay if none failed.

Set `PONYTEST_NO_DB=1` to disable persistence entirely, or
`PONYTEST_DB_DIR=path` to change the storage directory.

## Setting up and tearing down a test environment

### Set Up

Any kind of fixture or environment necessary for executing a
[UnitTest](pony_test-UnitTest.md) can be set up either in the tests
constructor or in a function called
[set_up()](pony_test-UnitTest.md#set_up).

[set_up()](pony_test-UnitTest.md#set_up) is called before the test
is executed. It is partial, if it errors, the test is not executed
but reported as failing during set up. The test's
[TestHelper](pony_test-TestHelper.md) is handed to
[set_up()](pony_test-UnitTest.md#set_up) in order to log messages
or access the tests [Env](builtin-Env.md) via
[TestHelper.env](pony_test-TestHelper.md#let-env-env-val).

### Tear Down

Each unit test object may define a
[tear_down()](pony_test-UnitTest.md#tear_down) function. This is
called after the test has finished to allow tearing down of any
complex environment that had to be set up for the test.

The [tear_down()](pony_test-UnitTest.md#tear_down) function is
called for each test regardless of whether it passed or failed.
If a test times out
[tear_down()](pony_test-UnitTest.md#tear_down) will be called
after timed_out() returns.

When a test is in an exclusion group, the
[tear_down()](pony_test-UnitTest.md#tear_down) call is considered
part of the tests run. The next test in the exclusion group will
not start until after
[tear_down()](pony_test-UnitTest.md#tear_down) returns on the
current test.

The test's [TestHelper](pony_test-TestHelper.md) is handed to
[tear_down()](pony_test-UnitTest.md#tear_down) and it is permitted
to log messages and call assert functions during tear down.

### Example

The following example creates a temporary directory in the
[set_up()](pony_test-UnitTest.md#set_up) function and removes it
in the [tear_down()](pony_test-UnitTest.md#tear_down) function,
thus simplifying the test function itself:

```pony
use "pony_test"
use "files"

class iso TempDirTest
  var tmp_dir: (FilePath | None) = None

  fun name(): String => "temp-dir"

  fun ref set_up(h: TestHelper)? =>
    tmp_dir = FilePath.mkdtemp(FileAuth(h.env.root), "temp-dir")?

  fun ref tear_down(h: TestHelper) =>
    try
      (tmp_dir as FilePath).remove()
    end

  fun apply(h: TestHelper)? =>
    let dir = tmp_dir as FilePath
    // do something inside the temporary directory
```

## Custom reporters

By default, PonyTest prints results to stdout. To receive structured results
programmatically, pass a `TestReporter` to the `PonyTest` constructor.

A `TestReporter` is any actor with three behaviours:

- `test_started(name: String)` — a test began executing.
- `test_complete(result: TestResult val)` — a test finished. `TestResult`
  carries the test name, pass/fail status, and log messages. Results arrive
  in completion order.
- `testing_complete(results: Array[TestResult val] val)` — all tests
  finished. The array is in registration order.

```pony
use "pony_test"

actor MyReporter
  be test_started(name: String) =>
    // ...

  be test_complete(result: TestResult val) =>
    // ...

  be testing_complete(results: Array[TestResult val] val) =>
    // ...

actor Main is TestList
  new create(env: Env) =>
    PonyTest(env, this, MyReporter)

  new make() => None

  fun tag tests(test: PonyTest) =>
    test(_MyTest)
```

When a reporter is supplied, PonyTest does not set the process exit code.
The reporter receives the results and the caller decides how to handle
failures. Without a reporter, PonyTest calls `env.exitcode(-1)` when any
test fails.

Two built-in reporters simplify meta-testing (running a sub-PonyTest from
within a test):

- `PassReporter(h)` completes the outer `TestHelper` when all sub-tests pass.
- `FailReporter(h)` completes the outer `TestHelper` when any sub-test fails.

"""

use "random"
use "time"
use @ponyint_assert_disable_popups[None]()

primitive _InOrder
  """
  Tests are dispatched in registration order (the default).
  """

class val _Shuffled
  """
  Tests are dispatched in a randomized order derived from the given seed.
  """
  let seed: U64

  new val create(seed': U64) => seed = seed'

  fun apply[A](array: Array[A]) =>
    """
    Shuffle the given array using this instance's seed. The same seed always
    produces the same permutation for the same input.
    """
    Rand.from_u64(seed).shuffle[A](array)

type _TestOrdering is (_InOrder | _Shuffled)
  """
  Controls the order in which tests are dispatched to their groups.
  """

actor PonyTest
  """
  Main test framework actor that organises tests, collates results,
  and reports them.
  """

  embed _groups: Array[(String, _Group)] = Array[(String, _Group)]
  embed _records: Array[_TestRecord] = Array[_TestRecord]
  embed _pending: Array[(_TestRunner, _Group)] = Array[(_TestRunner, _Group)]
  embed _list_names: Array[String] = Array[String]
  let _env: Env
  let _timers: Timers = Timers
  var _reporter: TestReporter
  let _has_custom_reporter: Bool
  var _ordering: _TestOrdering = _InOrder
  var _do_nothing: Bool = false
  var _verbose: Bool = false
  var _sequential: Bool = false
  var _no_prog: Bool = false
  var _list_only: Bool = false
  var _started: USize = 0
  var _finished: USize = 0
  var _any_found: Bool = false
  var _all_started: Bool = false
  // Filtering options
  var _exclude: String = ""
  var _label: String = ""
  var _only: String = ""

  new create(
    env: Env,
    list: TestList tag,
    reporter: (TestReporter | _StandardReporter) = _StandardReporter)
  =>
    """
    Create a PonyTest object and use it to run the tests from the given
    TestList.

    An optional `reporter` receives structured test results. When
    omitted, PonyTest uses the standard console output.
    """
    _env = env
    _has_custom_reporter =
      match reporter
      | let _: TestReporter => true
      else false
      end
    _reporter = _DefaultReporter(env.out, false, false)
    _process_opts()
    _reporter =
      match reporter
      | let r: TestReporter => r
      else _DefaultReporter(_env.out, _verbose, _no_prog)
      end
    _groups.push(("", _SimultaneousGroup))
    @ponyint_assert_disable_popups()
    list.tests(this)
    _all_tests_applied()

  fun tag property[T](prop: Property[T] iso,
    name': (String | None) = None,
    fixed_inputs: (Array[T] iso | None) = None)
  =>
    """
    Register a property test. After replaying stored failures, PonyTest
    checks each value in `fixed_inputs` in order before generating samples.
    A fixed input can be outside the generator's range. The first fixed
    input that fails stops the test. See the package documentation for
    examples and the effect on statistics.
    """
    this(_PropertyTest[T](consume prop, name', consume fixed_inputs))

  fun tag stateful_property[S, M, Cmd: Stringable val](
    prop: StatefulProperty[S, M, Cmd] iso,
    name': (String | None) = None)
  =>
    """
    Register a stateful property test.
    """
    this(_StatefulPropertyTest[S, M, Cmd](consume prop, name'))

  be apply(test: UnitTest iso) =>
    """
    Run the given test, subject to our filters and options.
    """
    if _do_nothing then
      return
    end

    var name = test.name()

    // Ignore any tests that satisfy our "exclude" filter
    if (_exclude != "") and name.at(_exclude, 0) then
      return
    end

    // Ignore any tests that don't satisfy our "only" filter
    if (_only != "") and (not name.at(_only, 0)) then
      return
    end

    // Ignore tests when label arg is set and test label doesn't match
    if (_label != "") and (_label != test.label()) then
      return
    end

    _any_found = true

    if _list_only then
      _list_names.push(name)
      return
    end

    var index = _records.size()
    _records.push(_TestRecord(name))

    var group = _find_group(test.exclusion_group())
    let runner =
      _TestRunner(
        this,
        index,
        consume test,
        group,
        _verbose,
        _env,
        _timers)
    _pending.push((runner, group))

  fun ref _find_group(group_name: String): _Group =>
    """
    Find the group to use for the given group name, subject to the
    --sequential flag.
    """
    var name = group_name

    if _sequential then
      // Use the same group for all tests.
      name = "all"
    end

    for g in _groups.values() do
      if g._1 == name then
        return g._2
      end
    end

    // Group doesn't exist yet, make it.
    // We only need one simultaneous group, which we've already made. All new
    // groups are exclusive.
    let g = _ExclusiveGroup
    _groups.push((name, g))
    g

  be _test_started(id: USize) =>
    """
    A test has started running. Updates status tracking and notifies
    the reporter.
    """
    _started = _started + 1

    try
      _reporter.test_started(_records(id)?.name)
    else
      _Unreachable()
    end

  be _test_complete(id: USize, pass: Bool, log: Array[String] val) =>
    """
    A test has completed. Records the result, updates status tracking,
    and notifies the reporter.
    """
    _finished = _finished + 1

    try
      _records(id)?._result(pass, log)
      _reporter.test_complete(_records(id)?._to_result())
    else
      _Unreachable()
    end

    if _all_started and (_finished == _records.size()) then
      _finish()
    end

  be _all_tests_applied() =>
    """
    All our tests have been handed to apply(), setup for finishing
    """
    if _do_nothing then
      return
    end

    if not _any_found then
      // No tests left after applying our filters
      _env.out.print("No tests found")
      return
    end

    if _list_only then
      match _ordering
      | let s: _Shuffled =>
        _env.out.print("Test seed: " + s.seed.string())
        s.apply[String](_list_names)
      end
      for name in _list_names.values() do
        _env.out.print(name)
      end
      return
    end

    // Shuffle pending tests if requested, then dispatch all to their groups.
    // Buffered dispatch is always used: without shuffle, dispatch order matches
    // registration order. This works because Pony's FIFO message ordering
    // guarantees all apply messages arrive before _all_tests_applied.
    match _ordering
    | let s: _Shuffled =>
      _env.out.print("Test seed: " + s.seed.string())
      s.apply[(_TestRunner, _Group)](_pending)
    end

    for (runner, group) in _pending.values() do
      group(runner)
    end

    _all_started = true
    if _finished == _records.size() then
      _finish()
    end

  fun ref _process_opts() =>
    """
    Process our command line options.
    All command line arguments given must be recognised and make sense.
    State for specified options is stored in object fields.
    We don't use the options package because we aren't already dependencies.
    """
    var exe_name = ""

    for arg in _env.args.values() do
      if exe_name == "" then
        exe_name = arg
        continue
      end

      if arg == "--sequential" then
        _sequential = true
      elseif arg == "--verbose" then
        _verbose = true
      elseif arg == "--noprog" then
        _no_prog = true
      elseif arg == "--list" then
        _list_only = true
      elseif arg.compare_sub("--exclude=", 10) is Equal then
        _exclude = arg.substring(10)
      elseif arg.compare_sub("--label=", 8) is Equal then
        _label = arg.substring(8)
      elseif arg.compare_sub("--only=", 7) is Equal then
        _only = arg.substring(7)
      elseif arg == "--shuffle" then
        _ordering = _Shuffled(Time.cycles())
      elseif arg.compare_sub("--shuffle=", 10) is Equal then
        try
          _ordering = _Shuffled(arg.substring(10).u64()?)
        else
          _env.out.print("Invalid shuffle seed: " + arg.substring(10))
          _do_nothing = true
          return
        end
      else
        _env.out.print("Unrecognised argument \"" + arg + "\"")
        _env.out.print("")
        _env.out.print("Usage:")
        _env.out.print("  " + exe_name + " [options]")
        _env.out.print("")
        _env.out.print("Options:")
        _env.out.print("  --exclude=prefix  - Don't run tests whose names " +
          "start with the given prefix.")
        _env.out.print("  --only=prefix     - Only run tests whose names " +
          "start with the given prefix.")
        _env.out.print("  --verbose         - Show all test output.")
        _env.out.print("  --sequential      - Run tests sequentially.")
        _env.out.print("  --noprog          - Do not print progress messages.")
        _env.out.print("  --list            - List but do not run tests.")
        _env.out.print("  --label=label     - Only run tests with given label")
        _env.out.print("  --shuffle[=seed]  - Run tests in a random order, " +
          "optionally specifying a U64 seed.")
        _do_nothing = true
        return
      end
    end

  fun _finish() =>
    """
    All tests have completed. Notifies the reporter and, absent a
    custom reporter, sets a nonzero exit code on failure.
    """
    let size = _records.size()
    var results: Array[TestResult val] iso =
      recover iso Array[TestResult val](size) end
    var fail_count: USize = 0
    for rec in _records.values() do
      let r = rec._to_result()
      if not r.passed then fail_count = fail_count + 1 end
      results.push(r)
    end
    _reporter.testing_complete(consume results)
    if (fail_count > 0) and (not _has_custom_reporter) then
      _env.exitcode(-1)
    end
