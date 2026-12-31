interface ITest
  """
  Interface for a test that can be run.
  """
  fun apply() ?
    """
    Runs the test.
    """

class val TestHelper
  """
  Per unit test class that provides control, logging and assertion functions.

  Each unit test is given a TestHelper when it is run. This is val and so can
  be passed between methods and actors within the test without restriction.

  The assertion functions check the relevant condition and mark the test as a
  failure if appropriate. The success or failure of the condition is reported
  back as a Bool which can be checked if a different code path is needed when
  that condition fails.

  All assert functions take an optional message argument. This is simply a
  string that is printed as part of the error message when the condition fails.
  It is intended to aid identifying what failed.
  """

  let _verbose: Bool
  let _runner: _TestRunner
  let env: Env
    """
    The process environment.

    This is useful for getting the [root authority](builtin-AmbientAuth.md) in
    order to access the filesystem (See [files](files--index.md)) or the network
    (See [net](net--index.md)) in your tests.
    """

  new val _create(runner: _TestRunner, env': Env, verbose: Bool) =>
    env = env'
    _runner = runner
    _verbose = verbose

  fun _is_verbose(): Bool => _verbose

  fun log(msg: String, verbose: Bool = false) =>
    """
    Log the given message.

    The verbose parameter allows messages to be printed only when the --verbose
    command line option is used. For example, by default assert failures are
    logged, but passes are not. With --verbose both passes and fails are
    reported.

    Logs are printed one test at a time to avoid interleaving log lines from
    concurrent tests.
    """
    _runner.log(msg, verbose)

  fun fail(msg: String = "Test failed") =>
    """
    Flag the test as having failed.
    """
    _runner.fail(msg)

  fun assert_true(actual: Bool, msg: String = "", loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the given expression is true.
    """
    if not actual then
      fail(_format_loc(loc) + "Assert true failed. " + msg)
      return false
    end
    if _verbose then
      log(_format_loc(loc) + "Assert true passed. " + msg, true)
    end
    true

  fun assert_false(actual: Bool, msg: String = "", loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the given expression is false.
    """
    if actual then
      fail(_format_loc(loc) + "Assert false failed. " + msg)
      return false
    end
    if _verbose then
      log(_format_loc(loc) + "Assert false passed. " + msg, true)
    end
    true

  fun assert_error(test: ITest box, msg: String = "", loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the given test function throws an error when run.
    """
    try
      test()?
      fail(_format_loc(loc) + "Assert error failed. " + msg)
      false
    else
      if _verbose then
        log(_format_loc(loc) + "Assert error passed. " + msg, true)
      end
      true
    end

  fun assert_no_error(
    test: ITest box,
    msg: String = "",
    loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the given test function does not throw an error when run.
    """
    try
      test()?
      if _verbose then
        log(_format_loc(loc) + "Assert no error passed. " + msg, true)
      end
      true
    else
      fail(_format_loc(loc) + "Assert no error failed. " + msg)
      false
    end

  fun assert_is[A](
    expect: A,
    actual: A,
    msg: String = "",
    loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the 2 given expressions resolve to the same instance
    """
    _check_is[A]("is", consume expect, consume actual, msg, loc)

  fun _check_is[A](
    check: String,
    expect: A,
    actual: A,
    msg: String,
    loc: SourceLoc)
    : Bool
  =>
    """
    Check that the 2 given expressions resolve to the same instance
    """
    if expect isnt actual then
      fail(_format_loc(loc) + "Assert " + check + " failed. " + msg +
        " Expected (" + (digestof expect).string() + ") is (" +
        (digestof actual).string() + ")")
      return false
    end

    if _verbose then
      log(
        _format_loc(loc) + "Assert " + check + " passed. " + msg +
          " Got (" + (digestof expect).string() + ") is (" +
          (digestof actual).string() + ")",
        true)
    end
    true

  fun assert_eq[A: (Equatable[A] #read & Stringable #read)]
    (expect: A, actual: A, msg: String = "", loc: SourceLoc = __loc): Bool
  =>
    """
    Assert that the 2 given expressions are equal.
    """
    _check_eq[A]("eq", expect, actual, msg, loc)

  fun _check_eq[A: (Equatable[A] #read & Stringable #read)]
    (check: String, expect: A, actual: A, msg: String, loc: SourceLoc)
    : Bool
  =>
    """
    Check that the 2 given expressions are equal.
    """
    if expect != actual then
      fail(_format_loc(loc) + "Assert " + check + " failed. " + msg +
        " Expected (" + expect.string() + ") == (" + actual.string() + ")")
      return false
    end

    if _verbose then
      log(_format_loc(loc) + "Assert " + check + " passed. " + msg +
        " Got (" + expect.string() + ") == (" + actual.string() + ")", true)
    end
    true

  fun assert_isnt[A](
    not_expect: A,
    actual: A,
    msg: String = "",
    loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the 2 given expressions resolve to different instances.
    """
    _check_isnt[A]("isn't", consume not_expect, consume actual, msg, loc)

  fun _check_isnt[A](
    check: String,
    not_expect: A,
    actual: A,
    msg: String,
    loc: SourceLoc)
    : Bool
  =>
    """
    Check that the 2 given expressions resolve to different instances.
    """
    if not_expect is actual then
      fail(_format_loc(loc) + "Assert " + check + " failed. " + msg +
        " Expected (" + (digestof not_expect).string() + ") isnt (" +
        (digestof actual).string() + ")")
      return false
    end

    if _verbose then
      log(
        _format_loc(loc) + "Assert " + check + " passed. " + msg +
          " Got (" + (digestof not_expect).string() + ") isnt (" +
          (digestof actual).string() + ")",
        true)
    end
    true

  fun assert_ne[A: (Equatable[A] #read & Stringable #read)]
    (not_expect: A, actual: A, msg: String = "", loc: SourceLoc = __loc): Bool
  =>
    """
    Assert that the 2 given expressions are not equal.
    """
    _check_ne[A]("ne", not_expect, actual, msg, loc)

  fun _check_ne[A: (Equatable[A] #read & Stringable #read)]
    (check: String, not_expect: A, actual: A, msg: String, loc: SourceLoc)
    : Bool
  =>
    """
    Check that the 2 given expressions are not equal.
    """
    if not_expect == actual then
      fail(_format_loc(loc) + "Assert " + check + " failed. " + msg +
        " Expected (" + not_expect.string() + ") != (" + actual.string() +
        ")")
      return false
    end

    if _verbose then
      log(
        _format_loc(loc) + "Assert " + check + " passed. " + msg +
          " Got (" + not_expect.string() + ") != (" + actual.string() + ")",
        true)
    end
    true

  fun assert_array_eq[A: (Equatable[A] #read & Stringable #read)](
    expect: ReadSeq[A],
    actual: ReadSeq[A],
    msg: String = "",
    loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the contents of the 2 given ReadSeqs are equal.

    The type parameter of this function is the type parameter of the
    elements in both ReadSeqs. For instance, when comparing two `Array[U8]`,
    you should call this method as follows:

    ```pony
    fun apply(h: TestHelper) =>
      let a: Array[U8] = [1; 2; 3]
      let b: Array[U8] = [1; 2; 3]
      h.assert_array_eq[U8](a, b)
    ```
    """
    var ok = true

    if expect.size() != actual.size() then
      ok = false
    else
      try
        var i: USize = 0
        while i < expect.size() do
          if expect(i)? != actual(i)? then
            ok = false
            break
          end

          i = i + 1
        end
      else
        ok = false
      end
    end

    if not ok then
      fail(_format_loc(loc) + "Assert EQ failed. " + msg + " Expected (" +
        _print_array[A](expect) + ") == (" + _print_array[A](actual) + ")")
      return false
    end

    if _verbose then
      log(
        _format_loc(loc) + "Assert EQ passed. " + msg + " Got (" +
          _print_array[A](expect) + ") == (" + _print_array[A](actual) + ")",
        true)
    end
    true

  fun assert_array_eq_unordered[A: (Equatable[A] #read & Stringable #read)](
    expect: ReadSeq[A],
    actual: ReadSeq[A],
    msg: String = "",
    loc: SourceLoc = __loc)
    : Bool
  =>
    """
    Assert that the contents of the 2 given ReadSeqs are equal ignoring order.

    The type parameter of this function is the type parameter of the
    elements in both ReadSeqs. For instance, when comparing two `Array[U8]`,
    you should call this method as follows:

    ```pony
    fun apply(h: TestHelper) =>
      let a: Array[U8] = [1; 2; 3]
      let b: Array[U8] = [1; 3; 2]
      h.assert_array_eq_unordered[U8](a, b)
    ```
    """
    try
      let missing = Array[box->A]
      let consumed = Array[Bool].init(false, actual.size())
      for e in expect.values() do
        var found = false
        var i: USize = -1
        for a in actual.values() do
          i = i + 1
          if consumed(i)? then continue end
          if e == a then
            consumed.update(i, true)?
            found = true
            break
          end
        end
        if not found then
          missing.push(e)
        end
      end

      let extra = Array[box->A]
      for (i, c) in consumed.pairs() do
        if not c then extra.push(actual(i)?) end
      end

      if (extra.size() != 0) or (missing.size() != 0) then
        fail(
          _format_loc(loc) + "Assert EQ_UNORDERED failed. " + msg +
            " Expected (" + _print_array[A](expect) + ") == (" +
            _print_array[A](actual) + "):" +
            "\nMissing: " + _print_array[box->A](missing) +
            "\nExtra: " + _print_array[box->A](extra))
        return false
      end
      if _verbose then
        log(
          _format_loc(loc) + "Assert EQ_UNORDERED passed. " + msg + " Got (" +
            _print_array[A](expect) + ") == (" + _print_array[A](actual) + ")",
          true)
      end
      true
    else
      fail("Assert EQ_UNORDERED failed from an internal error.")
      false
    end

  fun _format_loc(loc: SourceLoc): String =>
    loc.file() + ":" + loc.line().string() + ": "

  fun _print_array[A: Stringable #read](array: ReadSeq[A]): String =>
    """
    Generate a printable string of the contents of the given readseq to use in
    error messages.

    The type parameter of this function is the type parameter of the
    elements in the ReadSeq.
    """
    "[len=" + array.size().string() + ": " + ", ".join(array.values()) + "]"

  fun long_test(timeout: U64) =>
    """
    Call this in `UnitTest.apply` to let the test continue after `apply`
    returns. The timer starts after `apply` returns and stays active across
    registered properties. Pass the timeout in nanoseconds. PonyTest ignores
    a second request while a timer runs. See `complete` for how registered
    properties and expected actions can finish the test automatically.
    """
    _runner.long_test(timeout)

  fun complete(success: Bool) =>
    """
    Call `complete(true)` when the test succeeds. PonyTest still checks
    all registered properties before it reports success. If any assertion
    fails, the test fails. Call `complete(false)` to fail the whole test
    immediately.

    When you call `long_test`, PonyTest can finish the test automatically
    after all registered properties and expected actions finish.
    Call `complete(true)` to stop waiting for unit actions. PonyTest
    ignores later calls to `TestHelper.expect_action`. Each property
    still waits for its own actions.
    """
    _runner.complete(success)

  fun expect_action(name: String) =>
    """
    Call `TestHelper.long_test` in `UnitTest.apply` to make PonyTest wait
    for unit actions. A call to `PropertyHelper.long_test` alone sets a
    timeout for the property.

    Register an action. PonyTest waits until the action finishes or you
    call `complete(true)`. Actions can finish in any order. In a callback,
    register the next action before you complete the last pending action.
    Otherwise the test can finish before PonyTest receives the new
    expectation.
    """
    _runner.expect_action(name)

  fun complete_action(name: String) =>
    """
    Call this once for each action you register with `expect_action`.
    Completing the last action lets the test finish automatically once
    all registered properties pass. Call `complete(true)` to stop waiting
    for unit actions. If the test times out, PonyTest lists only
    the actions that are still pending.

    PonyTest matches actions by name. Use a different name for a new
    action if a callback can still complete an earlier one.
    """
    _runner.complete_action(name, true)

  fun fail_action(name: String) =>
    """
    Call to fail an action, which will also cause the entire test to fail
    immediately, without waiting the rest of the outstanding actions.

    The name of the failed action will be included in the failure output.

    Usually the action name should be an expected action set up by a call to
    expect_action, but failing unexpected actions will also fail the test.
    """
    _runner.complete_action(name, false)

  fun dispose_when_done(disposable: DisposableActor) =>
    """
    Pass a disposable actor to be disposed of when the test is complete.
    The actor will be disposed no matter whether the test succeeds or fails.

    If the test is already tearing down, the actor will be disposed immediately.
    """
    _runner.dispose_when_done(disposable)

  fun val for_all[T](
    gen: Generator[T] val,
    params: PropertyParams = PropertyParams)
    : ForAll[T]
  =>
    """
    Run an inline property check with one argument.
    Pass `params` to override the default `PropertyParams`.
    Supply `fixed_inputs` when you call the returned checker.
    """
    ForAll[T](gen, this, params)

  fun val for_all2[T1, T2](
    gen1: Generator[T1] val,
    gen2: Generator[T2] val,
    params: PropertyParams = PropertyParams)
    : ForAll2[T1, T2]
  =>
    """
    Run an inline property check with two arguments.
    Pass `params` to override the default `PropertyParams`.
    Supply `fixed_inputs` when you call the returned checker.
    """
    ForAll2[T1, T2](gen1, gen2, this, params)

  fun val for_all3[T1, T2, T3](
    gen1: Generator[T1] val,
    gen2: Generator[T2] val,
    gen3: Generator[T3] val,
    params: PropertyParams = PropertyParams)
    : ForAll3[T1, T2, T3]
  =>
    """
    Run an inline property check with three arguments.
    Pass `params` to override the default `PropertyParams`.
    Supply `fixed_inputs` when you call the returned checker.
    """
    ForAll3[T1, T2, T3](gen1, gen2, gen3, this, params)

  fun val for_all4[T1, T2, T3, T4](
    gen1: Generator[T1] val,
    gen2: Generator[T2] val,
    gen3: Generator[T3] val,
    gen4: Generator[T4] val,
    params: PropertyParams = PropertyParams)
    : ForAll4[T1, T2, T3, T4]
  =>
    """
    Run an inline property check with four arguments.
    Pass `params` to override the default `PropertyParams`.
    Supply `fixed_inputs` when you call the returned checker.
    """
    ForAll4[T1, T2, T3, T4](gen1, gen2, gen3, gen4, this, params)

  fun _fail_sample(msg: String, sample_id: U64) =>
    _runner._fail_sample(msg, sample_id)

  fun _long_test_sample(timeout: U64, sample_id: U64) =>
    _runner.long_test(timeout, sample_id)

  fun _complete_sample(success: Bool, sample_id: U64) =>
    _runner.complete(success, sample_id)

  fun _expect_action_sample(name: String, sample_id: U64) =>
    _runner.expect_action(name, sample_id)

  fun _complete_action_sample(
    name: String,
    success: Bool,
    sample_id: U64)
  =>
    _runner.complete_action(name, success, sample_id)

  fun _dispose_when_done_sample(
    disposable: DisposableActor,
    sample_id: U64)
  =>
    _runner.dispose_when_done(disposable, sample_id)

  fun _property_classify(label: String, sample_id: U64) =>
    _runner._property_classify(label, sample_id)

  fun _property_tabulate(
    heading: String,
    label: String,
    sample_id: U64)
  =>
    _runner._property_tabulate(heading, label, sample_id)

  fun _property_cover(
    condition: Bool,
    label: String,
    min_pct: F64,
    sample_id: U64)
  =>
    _runner._property_cover(condition, label, min_pct, sample_id)

  fun _property_target(score: F64, label: String, sample_id: U64) =>
    _runner._property_target(score, label, sample_id)

  fun _start_property(exec: _PropertyExecution iso) =>
    """
    Enter property mode.
    """
    _runner._start_property(consume exec)
