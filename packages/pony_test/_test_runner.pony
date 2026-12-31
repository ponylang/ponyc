use "collections"
use "time"

actor _TestRunner
  """
  Per unit test actor that runs the test and keeps the log for it.

  Also drives property-based tests in sync mode (default) or async
  mode (when the test calls `long_test`). Both modes defer after
  each sample so that `fail` behaviors from assertions arrive before
  the pass/fail decision.
  """

  let _ponytest: PonyTest
  let _id: USize
  let _group: _Group
  let _test: UnitTest iso
  let _log_verbose: Bool
  let _timers: Timers
  let _helper: TestHelper
  var _test_log: Array[String] iso = recover Array[String] end
  embed _expect_actions: Array[String] = Array[String]
  embed _disposables: Array[DisposableActor] = Array[DisposableActor]
  var _pass: Bool = false
  var _fun_finished: Bool = false
  var _unit_actions_done: Bool = false
  var _completed: Bool = false
  var _tearing_down: Bool = false
  var _unit_timer: (Timer tag | None) = None
  var _property_timer: (Timer tag | None) = None
  var _property_exec: (_PropertyExecution | None) = None
  embed _property_queue: Array[_PropertyExecution iso] =
    Array[_PropertyExecution iso]
  var _property_phase: _PropertyPhase val = _PropertyIdle
  var _prop_sample_id: U64 = 0
  var _fixed_input: (USize | None) = None
  embed _prop_actions: Map[String, U64] = Map[String, U64]
  var _prop_sample_pass: Bool = true
  var _prop_explicit: Bool = false
  var _prop_disposables_base: USize = 0

  new create(
    ponytest: PonyTest,
    id: USize,
    test: UnitTest iso,
    group: _Group,
    verbose: Bool,
    env: Env,
    timers: Timers)
  =>
    """
    Create a new test runner.
    ponytest - The authority we report everything to.
    id - Test identifier needed when reporting to ponytest.
    test - The test to run.
    group - The group this test is in, which must be notified when we finish.
    env - The system environment, which is made available to tests.
    timers - The timer group we use to set long test timeouts.
    """
    _ponytest = ponytest
    _id = id
    _test = consume test
    _group = group
    _log_verbose = verbose
    _timers = timers
    _helper = TestHelper._create(this, env, verbose)

  be run() =>
    """
    Run our test.
    """
    _pass = true
    _ponytest._test_started(_id)

    try
      _test.set_up(_helper)?
      try
        _test(_helper)?
      else
        log("Test threw an error", false)
        _pass = false
      end
    else
      log("Test threw an error during set_up", false)
      _pass = false
    end

    // Send ourselves a message to allow helper messages to reach us first.
    _finished()

  be log(msg: String, verbose: Bool) =>
    """
    Log the given message.

    The verbose parameter allows messages to be printed only when the --verbose
    command line option is used.

    Logs are printed one test at a time to avoid interleaving log lines from
    concurrent tests.
    """
    _log(msg, verbose)

  be fail(msg: String) =>
    """
    Flag the test as having failed.
    """
    _pass = false
    if _property_exec isnt None then
      _prop_sample_pass = false
    end
    _log(msg, false)

  fun ref _accept_sample_result(
    sample_id: U64,
    event: String = "",
    action: (String | None) = None,
    failure: Bool = false)
    : Bool
  =>
    if sample_id != _prop_sample_id then
      if _log_verbose and (event.size() > 0) then
        let detail =
          match action
          | let name: String => " \"" + name + "\""
          else ""
          end
        _log(
          "unexpected " + event + detail + " for sample " +
            sample_id.string() + ". Currently at sample " +
            _prop_sample_id.string(),
          true)
      end
      return false
    end
    // A rejected attempt can report a failure before its ID retires.
    // The ID stays current until the runner processes long_test.
    match _property_exec
    | let exec: _PropertyExecution =>
      if exec.stale_replay() then
        // Keep failures from saved inputs. An invalid shrink candidate
        // must never replace the original failure.
        return failure and _property_phase.in_replay()
      end
      failure or not exec.sample_rejected()
    else
      // Cancellation clears the property before queued results arrive.
      not _completed
    end

  be _fail_sample(msg: String, sample_id: U64) =>
    """
    Flag a property sample as having failed, guarded by sample_id.
    Stale failures from earlier samples are discarded.
    """
    if not _accept_sample_result(sample_id, "fail" where failure = true) then
      return
    end
    _pass = false
    _prop_sample_pass = false
    _log(msg, false)

  be complete(success: Bool, sample_id: U64 = U64.max_value()) =>
    """
    Complete one property sample or request completion of the unit test.
    Unit test success waits for registered properties. Failure stops them.
    """
    if sample_id != U64.max_value() then
      if not _accept_sample_result(
        sample_id, "sample complete" where failure = not success)
      then
        return
      end
      _property_phase.sample_complete(success, this)
      return
    end

    // Explicit success ends the unit work. The test can pass only
    // after all registered properties pass.
    if success then
      _log("Complete(true) called", true)
      _unit_actions_done = true
      _expect_actions.clear()
    end
    _complete_test(success)

  be _check_unit_actions() =>
    // An earlier action or property can finish before a queued
    // expectation arrives. Only a unit timer covers all properties.
    if _completed then return end
    if (_unit_timer isnt None) and (_expect_actions.size() > 0) then return end
    _complete_test(true)

  fun ref _cancel_properties() =>
    _property_queue.clear()
    _property_phase = _PropertyIdle
    _property_exec = None

  fun ref _complete_test(success: Bool) =>
    if not success then
      _pass = false
      _log("Complete(false) called", false)
      _cancel_properties()
    elseif _property_exec isnt None then
      // A registered property still has to report its own result.
      return
    end

    _cancel_property_timer()
    match _unit_timer = None
    | let timer: Timer tag => _timers.cancel(timer)
    end

    _completed = true
    _tear_down()

  be expect_action(name: String, sample_id: U64 = U64.max_value()) =>
    """
    Register an action for the unit test or the current sample.
    """
    if sample_id != U64.max_value() then
      if not _accept_sample_result(sample_id, "expect action", name) then
        return
      end
      _property_phase.expect_action(name, this)
      return
    end
    if _unit_actions_done then return end
    _log("Action expected: " + name, true)
    _expect_actions.push(name)

  be complete_action(
    name: String,
    success: Bool,
    sample_id: U64 = U64.max_value())
  =>
    """
    A failed action fails the test or sample. After the last successful
    action, check whether the test or sample can finish.
    """
    if sample_id != U64.max_value() then
      if not _accept_sample_result(sample_id, "action", name, not success) then
        return
      end
      _property_phase.action_complete(name, success, this)
      return
    end

    if success then
      _log("Action completed: " + name, true)
      if _unit_actions_done then return end
    else
      _log("Action failed: " + name, false)
      _complete_test(false)
      return
    end

    for (i, action) in _expect_actions.pairs() do
      if action == name then
        try _expect_actions.delete(i)? else _Unreachable() end
        break
      end
    end

    if _expect_actions.size() == 0 then
      _check_unit_actions()
    end

  be dispose_when_done(
    disposable: DisposableActor,
    sample_id: U64 = U64.max_value())
  =>
    """
    Pass a disposable actor to be disposed of when the test is complete.
    The actor will be disposed no matter whether the test succeeds or fails.

    If the test is already tearing down, the actor will be disposed immediately.
    """
    if sample_id != U64.max_value() then
      if sample_id != _prop_sample_id then
        _log("Unexpected dispose_when_done for sample " +
          sample_id.string() + ". Currently at sample " +
          _prop_sample_id.string(), true)
        disposable.dispose()
        return
      end
    end
    if _tearing_down then
      disposable.dispose()
    else
      _disposables.push(disposable)
    end

  be _finished() =>
    """
    Called when the test function completes.
    Properties can still request async mode after the test function returns.
    """
    _fun_finished = true
    if _completed then
      _tear_down()
      return
    end

    if _property_exec isnt None then
      _property_apply_done()
      return
    end

    if not _is_long_test() then
      _log("Short test finished", true)
      _completed = true
    end

    _tear_down()

  be _property_apply_done() =>
    if _property_exec isnt None then
      return
    end
    if not _is_long_test() then
      _completed = true
    end
    _tear_down()

  fun _is_long_test(): Bool =>
    (_unit_timer isnt None) or (_property_timer isnt None)

  be long_test(timeout: U64, sample_id: U64 = U64.max_value()) =>
    if _completed then return end
    let unit = sample_id == U64.max_value()
    if (not unit) and
      ((_property_exec is None) or (sample_id != _prop_sample_id))
    then
      return
    end

    if _is_long_test() then
      _log("Attempt to register duplicate long test for " + _test.name(), true)
      return
    end

    match _property_phase
    | _SyncSampling => _property_phase = _AsyncSampling
    | _SyncShrinking => _property_phase = _AsyncShrinking
    | _SyncRegressionReplay => _property_phase = _AsyncRegressionReplay
    end
    _start_timer(timeout, unit)

  fun ref _start_timer(timeout: U64, unit: Bool) =>
    _log("Long test, timeout " + timeout.string(), true)
    let timer =
      Timer(
        object iso
          let _runner: _TestRunner = this

          fun apply(timer: Timer, count: U64): Bool =>
            _runner._timeout(timer)
            false

          fun cancel(timer: Timer) => None
        end,
        timeout)
    if unit then
      _unit_timer = timer
    else
      _property_timer = timer
    end
    _timers(consume timer)

  fun ref _cancel_property_timer() =>
    match _property_timer = None
    | let timer: Timer tag => _timers.cancel(timer)
    end

  be _timeout(timer: Timer tag) =>
    // A cancelled timer can already have sent its notification.
    if _completed or
      ((timer isnt _unit_timer) and (timer isnt _property_timer))
    then
      return
    end

    _log("Test timed out without completing", false)
    match (_fixed_input, _property_exec)
    | (let n: USize, let exec: _PropertyExecution) =>
      _log(_fixed_failure(n, exec), false)
    end
    for action in _expect_actions.values() do
      _log("Action never completed: " + action, false)
    end
    for (action, count) in _prop_actions.pairs() do
      let prefix: String =
        if count > 1 then
          "Property action never completed (" + count.string() + " pending): "
        else
          "Property action never completed: "
        end
      _log(prefix + action, false)
    end
    _pass = false
    _completed = true
    _cancel_properties()
    _test.timed_out(_helper)
    _tear_down()

  fun ref _log(msg: String, verbose: Bool) =>
    """
    Write the given message direct to our log.
    """
    if not verbose or _log_verbose then
      _test_log.push(msg)
    end

  fun ref _tear_down() =>
    """
    Check if the test has finished and tear it down if necessary.
    """
    if _fun_finished and _completed and not _tearing_down then
      // We're ready for tear down.
      _log("Tearing down test", true)
      _tearing_down = true
      _test.tear_down(_helper)

      // Dispose all collected disposable actors.
      for disposable in _disposables.values() do
        disposable.dispose()
      end

      // Send ourselves a message to allow helper messages to reach us first.
      _close()
    end

  be _close() =>
    """
    Close down this test and send a report.
    """
    // Tell ponytest before the group. The group may start a new test, and
    // ponytest must record this test's completion first or exclusion
    // reporting looks broken.
    let complete_log = _test_log = recover Array[String] end
    _ponytest._test_complete(_id, _pass, consume complete_log)

    _group._test_complete(this)

  // Property mode support
  be _start_property(exec: _PropertyExecution iso) =>
    if _completed then return end
    if _property_exec isnt None then
      _property_queue.push(consume exec)
      return
    end
    _property_exec = consume exec
    _prop_sample_pass = true
    _prop_disposables_base = _disposables.size()

    if _is_long_test() then
      _property_phase = _AsyncSampling
      _next_property_sample()
    else
      _property_phase = _SyncSampling
      _replay_or_sample()
    end

  fun ref _replay_or_sample() =>
    match _property_exec
    | let exec: _PropertyExecution =>
      _dispose_sample_resources()
      _prop_sample_pass = true
      _property_phase =
        if _property_phase is _AsyncSampling then _AsyncRegressionReplay
        else _SyncRegressionReplay
        end
      let helper = _sample_helper()
      // Fixed inputs and stored failures both run outside the random
      // sample budget and skip statistics, targeting and shrinking.
      if not exec.check_regression(helper) then
        _fixed_input = exec.run_fixed_input(helper)
        if _fixed_input is None then
          _run_property_sample(exec, helper)
          return
        end
      end
      _property_sample_done(_prop_sample_id)
    end

  fun _sample_helper(): PropertyHelper =>
    PropertyHelper._create(_helper, _prop_sample_id)

  fun ref _run_property_sample(
    exec: _PropertyExecution,
    helper: PropertyHelper)
  =>
    // A queued property inherits async dispatch even when it has not
    // registered its own timer yet.
    _property_phase =
      if _property_phase is _AsyncRegressionReplay then _AsyncSampling
      else _SyncSampling
      end
    if not exec.has_more_samples() then
      exec.report()
      _property_check_coverage()
      return
    end

    _dispose_sample_resources()
    _prop_sample_pass = true
    exec.run_sample(helper)
    _property_sample_done(_prop_sample_id)

  fun ref _check_sample_actions() =>
    // The property can register another action after completing this one.
    _property_sample_done(_prop_sample_id)

  fun ref _complete_async_sample(success: Bool) =>
    if not success then _prop_sample_pass = false end
    _prop_explicit = true
    _property_sample_done(_prop_sample_id)

  be _property_sample_done(sample_id: U64) =>
    """
    Only one request can finish a sample. Check queued assertions and
    the current phase first. Pending actions block automatic success.
    """
    if _completed or (sample_id != _prop_sample_id) then return end
    match _property_exec
    | let exec: _PropertyExecution =>
      if _has_pending_actions() then
        if (not _prop_explicit) and exec.last_sample_passed() then
          if not _is_long_test() then _start_timer(exec.timeout(), false) end
          return
        end
        _prop_actions.clear()
      end
      _prop_explicit = false
      // The unit test uses the maximum ID. Never assign it to a sample.
      if _prop_sample_id == (U64.max_value() - 1) then
        _abort_property("Property sample IDs exhausted")
        return
      end
      _prop_sample_id = _prop_sample_id + 1
      if exec.sample_rejected() then
        _finish_rejected_sample(exec)
      elseif exec.has_error() then
        _abort_property(exec.error_message())
      else
        _property_phase.decide(exec, this)
      end
    end

  fun ref _finish_rejected_sample(exec: _PropertyExecution) =>
    if _prop_sample_pass and exec.last_sample_passed() then
      _next_property_sample()
      return
    end

    // The rejected command cannot supply a regression input. Keep
    // any failures that earlier samples already recorded.
    if exec.recorded_failure_count() > 0 then
      exec.report_all_failures()
      exec.save_all_regressions()
    end
    if _prop_sample_pass and exec.has_error() then
      _abort_property(exec.error_message())
    else
      _abort_property("Property failed before StepReject" + exec.sample_repr())
    end

  fun ref _finish_sync_sample(exec: _PropertyExecution) =>
    if _prop_sample_pass and exec.last_sample_passed() then
      exec.sample_passed()
      _run_property_sample(exec, _sample_helper())
    else
      exec.sample_failed()
      _property_handle_failure_sync(exec)
    end

  fun ref _finish_async_sample(exec: _PropertyExecution) =>
    if _prop_sample_pass and exec.last_sample_passed() then
      exec.sample_passed()
      _next_property_sample()
    else
      _pass = false
      _property_handle_failure(exec)
    end

  fun ref _abort_property(msg: String) =>
    _log(msg, false)
    _complete_test(false)

  fun _fixed_failure(n: USize, exec: _PropertyExecution): String =>
    "Property failed for fixed input " + n.string() + ": " + exec.sample_repr()

  fun ref _finish_regression_replay(exec: _PropertyExecution) =>
    match _fixed_input = None
    | let n: USize =>
      if (not _prop_sample_pass) or (not exec.last_sample_passed()) then
        _abort_property(_fixed_failure(n, exec))
        return
      end
    else
      if exec.stale_replay() then
        if (not _prop_sample_pass) or (not exec.last_sample_passed()) then
          _abort_property(
            "Property failed during incomplete replay for \"" + _test.name() +
              "\": " + exec.regression_repr())
          return
        end
      elseif not _prop_sample_pass then
        _abort_property(
          "Stored regression still fails for \"" + _test.name() +
            "\": " + exec.regression_repr())
        return
      end
      exec.clear_regression()
    end
    if _property_phase is _AsyncRegressionReplay then
      _property_phase = _AsyncSampling
      _next_property_sample()
    else
      _replay_or_sample()
    end

  fun ref _property_handle_failure_sync(exec: _PropertyExecution) =>
    if exec.needs_shrink() then
      exec.begin_shrink()
      _property_phase = _SyncShrinking
      _begin_shrink_phase()
    elseif exec.max_distinct_failures() > 1 then
      if not exec.is_duplicate_failure() then
        exec.record_failure(exec.sample_repr(), 0)
        _pass = false
        _log(
          "Property failed for sample " + exec.sample_repr() +
            " (after 0 shrinks) [failure " +
            exec.recorded_failure_count().string() + ", continuing]",
          false)
      end
      if exec.recorded_failure_count() >= exec.max_distinct_failures()
      then
        exec.report()
        exec.report_all_failures()
        exec.save_all_regressions()
        _property_queue.clear()
        _property_phase = _PropertyIdle
        _property_exec = None
        _property_apply_done()
      else
        exec.resume_after_failure()
        _run_property_sample(exec, _sample_helper())
      end
    else
      _log("no choices recorded, cannot shrink", false)
      exec.save_regression()
      exec.report()
      _pass = false
      _log(
        "Property failed for sample " + exec.sample_repr() +
          " (after 0 shrinks)", false)
      _property_queue.clear()
      _property_phase = _PropertyIdle
      _property_exec = None
      _property_apply_done()
    end

  be _begin_shrink_phase() =>
    _prop_sample_pass = true
    match _property_exec
    | let exec: _PropertyExecution =>
      if _property_phase is _AsyncShrinking then
        _property_shrink(exec)
      else
        _property_run_one_shrink(exec)
      end
    end

  fun ref _property_run_one_shrink(exec: _PropertyExecution) =>
    if exec.shrink_exhausted() then
      _property_shrink_done(exec)
      return
    end

    _run_shrink_candidate(exec)

  fun ref _run_shrink_candidate(exec: _PropertyExecution) =>
    _dispose_sample_resources()
    _prop_sample_pass = true

    let helper = _sample_helper()
    exec.run_shrink_candidate(helper)
    _property_sample_done(_prop_sample_id)

  fun ref _finish_shrink_candidate(exec: _PropertyExecution) =>
    // Only deferred failures still need acceptance.
    if (not _prop_sample_pass) and exec.last_sample_passed() then
      exec.accept_last_shrink()
    end
    if _property_phase is _AsyncShrinking then
      _property_shrink(exec)
    else
      _property_run_one_shrink(exec)
    end

  fun ref _property_shrink_done(exec: _PropertyExecution) =>
    if exec.max_distinct_failures() > 1 then
      if not exec.is_duplicate_failure() then
        exec.record_failure(exec.sample_repr(), exec.shrink_reductions())
        _pass = false
        _log(
          "Property failed for sample " + exec.sample_repr() +
            " (after " + exec.shrink_reductions().string() +
            " shrinks) [failure " +
            exec.recorded_failure_count().string() + ", continuing]",
          false)
      end
      if exec.recorded_failure_count() >= exec.max_distinct_failures()
      then
        exec.report()
        exec.report_all_failures()
        exec.save_all_regressions()
        _property_queue.clear()
        _property_phase = _PropertyIdle
        _property_exec = None
        _property_apply_done()
      else
        exec.resume_after_failure()
        _property_phase = _SyncSampling
        _run_property_sample(exec, _sample_helper())
      end
    else
      exec.save_regression()
      exec.report()
      _pass = false
      _log(
        "Property failed for sample " + exec.sample_repr() +
          " (after " + exec.shrink_reductions().string() + " shrinks)",
        false)
      _property_queue.clear()
      _property_phase = _PropertyIdle
      _property_exec = None
      _property_apply_done()
    end

  be _property_check_coverage() =>
    """
    Check coverage after queued helper calls and any switch to async mode.
    """
    if _completed then return end
    match _property_exec
    | let exec: _PropertyExecution =>
      if exec.recorded_failure_count() > 0 then
        exec.report_all_failures()
        exec.save_all_regressions()
        _pass = false
        _property_queue.clear()
      end
      if not exec.coverage_passed() then
        _abort_property("Property failed: insufficient coverage")
        return
      end
      if _property_queue.size() > 0 then
        try
          let next = _property_queue.shift()?
          _cancel_property_timer()
          _property_exec = consume next
          _prop_sample_pass = true
          _prop_disposables_base = _disposables.size()
          if _property_phase is _AsyncSampling then
            _next_property_sample()
          else
            _replay_or_sample()
          end
        else
          _Unreachable()
        end
      elseif _property_phase is _AsyncSampling then
        _finish_async_property(_pass)
      else
        _property_phase = _PropertyIdle
        _property_exec = None
        _property_apply_done()
      end
    end

  be _next_property_sample() =>
    if not _completed then _replay_or_sample() end

  fun ref _finish_async_property(success: Bool) =>
    _property_phase = _PropertyIdle
    _property_exec = None
    if success then
      _check_unit_actions()
    else
      complete(false)
    end

  fun ref _add_prop_action(name: String) =>
    _log("Action expected: " + name, true)
    _prop_actions.upsert(name, 1, {(old, n) => old + n })

  fun ref _remove_prop_action(name: String): Bool =>
    try
      let count = _prop_actions(name)?
      if count == 1 then
        _prop_actions.remove(name)?
      else
        _prop_actions(name) = count - 1
      end
      true
    else
      false
    end

  fun _has_pending_actions(): Bool =>
    _prop_actions.size() > 0

  fun ref _log_unexpected_action(name: String) =>
    _log(
      "Action '" + name + "' finished unexpectedly. ignoring.",
      true)

  fun ref _dispose_sample_resources() =>
    while _disposables.size() > _prop_disposables_base do
      try
        _disposables.pop()?.dispose()
      else
        _Unreachable()
      end
    end

  fun ref _property_handle_failure(exec: _PropertyExecution) =>
    exec.sample_failed()

    if exec.needs_shrink() then
      exec.begin_shrink()
      _property_phase = _AsyncShrinking
      _begin_shrink_phase()
    elseif exec.max_distinct_failures() > 1 then
      _pass = false
      if not exec.is_duplicate_failure() then
        exec.record_failure(exec.sample_repr(), 0)
        _log(
          "Property failed for sample " + exec.sample_repr() +
            " (after 0 shrinks) [failure " +
            exec.recorded_failure_count().string() + ", continuing]",
          false)
      end
      if exec.recorded_failure_count() >= exec.max_distinct_failures()
      then
        exec.report()
        exec.report_all_failures()
        exec.save_all_regressions()
        _property_queue.clear()
        _finish_async_property(false)
      else
        exec.resume_after_failure()
        _property_phase = _AsyncSampling
        _next_property_sample()
      end
    else
      _log("no choices recorded, cannot shrink", false)
      exec.save_regression()
      exec.report()
      fail(
        "Property failed for sample " + exec.sample_repr() +
          " (after 0 shrinks)")
      _property_queue.clear()
      _finish_async_property(false)
    end

  fun ref _property_shrink(exec: _PropertyExecution) =>
    if exec.shrink_exhausted() then
      if exec.max_distinct_failures() > 1 then
        _pass = false
        if not exec.is_duplicate_failure() then
          exec.record_failure(exec.sample_repr(), exec.shrink_reductions())
          _log(
            "Property failed for sample " + exec.sample_repr() +
              " (after " + exec.shrink_reductions().string() +
              " shrinks) [failure " +
              exec.recorded_failure_count().string() + ", continuing]",
            false)
        end
        if exec.recorded_failure_count() >= exec.max_distinct_failures()
        then
          exec.report()
          exec.report_all_failures()
          exec.save_all_regressions()
          _property_queue.clear()
          _finish_async_property(false)
        else
          exec.resume_after_failure()
          _property_phase = _AsyncSampling
          _next_property_sample()
        end
      else
        exec.save_regression()
        exec.report()
        let repr = exec.sample_repr()
        let rounds = exec.shrink_reductions()
        fail(
          "Property failed for sample " + repr +
            " (after " + rounds.string() + " shrinks)")
        _property_queue.clear()
        _finish_async_property(false)
      end
      return
    end

    _run_shrink_candidate(exec)

  be _property_classify(label: String, sample_id: U64) =>
    if not _accept_sample_result(sample_id) then return end
    if _property_phase.in_replay() then return end
    match _property_exec
    | let exec: _PropertyExecution =>
      exec.classify(label)
    end

  be _property_tabulate(
    heading: String,
    label: String,
    sample_id: U64)
  =>
    if not _accept_sample_result(sample_id) then return end
    if _property_phase.in_replay() then return end
    match _property_exec
    | let exec: _PropertyExecution =>
      exec.tabulate(heading, label)
    end

  be _property_cover(
    condition: Bool,
    label: String,
    min_pct: F64,
    sample_id: U64)
  =>
    if not _accept_sample_result(sample_id) then return end
    if _property_phase.in_replay() then return end
    match _property_exec
    | let exec: _PropertyExecution =>
      exec.cover(condition, label, min_pct)
    end

  be _property_target(score: F64, label: String, sample_id: U64) =>
    if not _accept_sample_result(sample_id) then return end
    if _property_phase.in_replay() then return end
    match _property_exec
    | let exec: _PropertyExecution =>
      if not exec.target(score, label) then
        let msg: String val =
          "Property failed: target() called with NaN score" +
            if label.size() > 0 then
              " (label: \"" + label + "\")"
            else
              ""
            end
        if exec.last_sample_passed() then
          _abort_property(msg)
        else
          // Let the queued failure decision save the failing input.
          _log(msg, false)
        end
      end
    end
