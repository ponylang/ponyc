class ref _StatefulPropertyExec[S, M, Cmd: Stringable val]
  is _PropertyExecution
  """
  Executes a `StatefulProperty[S, M, Cmd]` against generated samples,
  with interleaved step execution, shrinking, and regression persistence.
  """
  let _prop: StatefulProperty[S, M, Cmd]
  let _params: PropertyParams
  let _logger: TestHelper
  let _max_steps: USize
  embed _engine: _GenerationEngine
  var _current_sample: USize = 0
  var _pass: Bool = true
  var _has_error: Bool = false
  var _error_msg: String = ""
  var _cmd_trace: Array[Cmd] = Array[Cmd]
  var _sample_repr_str: String = ""
  var _shrinking: Bool = false
  var _shrink_failed_repr: String = ""
  var _shrink_done: Bool = false
  var _shrink_last_choices: (Array[_Choice val] val | None) = None
  var _shrink_last_spans: (Array[_Span val] val | None) = None
  var _shrink_last_repr: String = ""
  embed _recorded_failures: Array[(String, USize)] =
    Array[(String, USize)]
  embed _recorded_choice_seqs: Array[Array[_Choice val] val] =
    Array[Array[_Choice val] val]
  var _regressions: Array[Array[_Choice val] val] val =
    recover val Array[Array[_Choice val] val] end
  var _regression_idx: USize = 0
  var _stale_replay: Bool = false
  var _consecutive_rejections: USize = 0
  var _step_errored: Bool = false
  var _failed_at_step: (USize | None) = None

  new create(
    prop: StatefulProperty[S, M, Cmd] iso,
    params: PropertyParams,
    logger: TestHelper,
    env: Env)
  =>
    _logger = logger
    _prop = consume prop
    _params = params
    _max_steps = _prop.max_steps()
    _engine = _GenerationEngine(params, _prop.name(), env)

  fun ref run_fixed_input(h: PropertyHelper): (USize | None) => None

  fun ref check_regression(h: PropertyHelper): Bool =>
    _stale_replay = false
    if not _engine.regression_checked() then
      _engine.mark_regression_checked()
      _regressions = _engine.load_regressions(_logger)
      _regression_idx = 0
    end
    if _regression_idx < _regressions.size() then
      try
        _run_regression(h, _regressions(_regression_idx)?)
      else
        _Unreachable()
      end
      _regression_idx = _regression_idx + 1
      return true
    end
    false

  fun ref _run_regression(
    h: PropertyHelper,
    choices: Array[_Choice val] val)
  =>
    _stale_replay = not _replay_steps(h, choices)
    if _stale_replay then
      // The runner also checks for assertions queued by the steps.
      _pass = _failed_at_step is None
      return
    end

    match \exhaustive\ _failed_at_step
    | let step: USize =>
      _pass = false
      _has_error = true
      _error_msg =
        "Stored regression still fails for \"" + _prop.name() +
          "\": " + _format_sample_repr(step)
      _sample_repr_str = _format_sample_repr(step)
    | None =>
      _sample_repr_str = _format_sample_repr(None)
    end
    // Don't clear the regression here. Assertion-only failures
    // arrive as deferred `fail` behaviors after this method returns.
    // The runner defers and calls `clear_regression` if no failure
    // arrived.

  fun ref _replay_steps(
    h: PropertyHelper,
    choices: Array[_Choice val] val)
    : Bool
  =>
    """
    Return false if a draw cannot use the recorded choices or a step
    rejects the input. Keep any failure separate from this result.
    """
    _engine.replay(choices)
    _pass = true
    _cmd_trace.clear()
    _failed_at_step = None
    _step_errored = false

    let num_steps: USize =
      if _max_steps == 0 then
        0
      else
        _engine.rnd().usize(1, _max_steps)
      end

    if _engine.rnd()._replay_exhausted() then return false end

    let ctx =
      StatefulContext[S, M](
        _prop.initial_sut(),
        _prop.initial_model())

    if not _shrinking then
      _logger.log(
        "Replaying stored regression for \"" + _prop.name() + "\"")
    end

    var i: USize = 0
    while i < num_steps do
      let result = _prop.step(ctx, _engine.rnd(), h)
      // The step can draw a fresh value before we detect a mismatch.
      // Keep a failure, but do not check the resulting state.
      if _engine.rnd()._replay_exhausted() then
        match \exhaustive\ result
        | let cmd: Cmd => _cmd_trace.push(cmd)
        | StepFail =>
          _step_errored = true
          if _failed_at_step is None then _failed_at_step = i end
        | StepReject => None
        end
        return false
      end
      match \exhaustive\ result
      | let cmd: Cmd =>
        _cmd_trace.push(cmd)

        if (_failed_at_step is None) and
          (not _prop.invariant(ctx, h))
        then
          _failed_at_step = i
        end
      | StepReject => return false
      | StepFail =>
        _step_errored = true
        _failed_at_step = i
        break
      end

      i = i + 1
    end

    if _failed_at_step is None then
      if not _prop.final_check(ctx, h) then
        _failed_at_step = num_steps
      end
    else
      if not _step_errored then
        _prop.final_check(ctx, h)
      end
    end

    true

  fun ref run_sample(h: PropertyHelper) =>
    _stale_replay = false
    _has_error = false
    _error_msg = ""
    _step_errored = false
    _engine.begin_sample()

    let num_steps: USize =
      if _max_steps == 0 then
        0
      else
        _engine.rnd().usize(1, _max_steps)
      end

    let ctx =
      StatefulContext[S, M](
        _prop.initial_sut(),
        _prop.initial_model())
    _cmd_trace = Array[Cmd](num_steps)

    _pass = true

    _failed_at_step = None
    var i: USize = 0
    while i < num_steps do
      match \exhaustive\ _prop.step(ctx, _engine.rnd(), h)
      | let cmd: Cmd =>
        _cmd_trace.push(cmd)

        if (_failed_at_step is None) and
          (not _prop.invariant(ctx, h))
        then
          _failed_at_step = i
        end
      | StepReject =>
        _engine.reset_rnd()
        _consecutive_rejections = _consecutive_rejections + 1
        if _failed_at_step isnt None then
          _pass = false
          return
        end
        if _consecutive_rejections > _params.max_generator_retries then
          _engine.report_health_checks(_logger)
          _pass = false
          _has_error = true
          _error_msg =
            "Unable to generate valid commands, " +
            _consecutive_rejections.string() +
            " consecutive samples rejected"
          return
        end
        _current_sample = _current_sample + 1
        // The runner gives the next attempt its own sample ID.
        return
      | StepFail =>
        _step_errored = true
        _failed_at_step = i
        break
      end

      i = i + 1
    end

    if _failed_at_step is None then
      if not _prop.final_check(ctx, h) then
        _failed_at_step = num_steps
      end
    else
      if not _step_errored then
        _prop.final_check(ctx, h)
      end
    end

    _consecutive_rejections = 0
    _engine.inc_samples_run()

    match \exhaustive\ _failed_at_step
    | let step: USize =>
      _sample_repr_str = _format_sample_repr(step)
      _pass = false
    | None =>
      _sample_repr_str = ""
    end

  fun sample_rejected(): Bool => _consecutive_rejections > 0

  fun stale_replay(): Bool => _stale_replay

  fun ref last_sample_passed(): Bool => _pass

  fun timeout(): U64 => _params.timeout

  fun ref has_error(): Bool => _has_error

  fun ref error_message(): String => _error_msg

  fun ref sample_passed() =>
    _engine.collect_health_metrics()
    _current_sample = _current_sample + 1

  fun ref sample_failed() =>
    _engine.collect_health_metrics()
    _engine.capture_failure()
    // A helper can report a failure after all steps and checks return
    // successfully. Save the trace before shrinking replaces it.
    if _pass then _sample_repr_str = _format_sample_repr(None) end

  fun ref has_more_samples(): Bool =>
    _current_sample < _params.num_samples

  fun ref needs_shrink(): Bool =>
    _engine.failing_choices().size() > 0

  fun ref begin_shrink() =>
    _shrinking = true
    _shrink_failed_repr = _sample_repr_str
    _shrink_done = false
    _engine.begin_shrink()

  fun ref run_shrink_candidate(h: PropertyHelper) =>
    _stale_replay = false
    _shrink_last_choices = None
    _shrink_last_spans = None

    let candidate =
      match _engine.next_shrink_candidate()
      | let c: Array[_Choice val] val => c
      else
        _shrink_done = true
        return
      end

    _stale_replay = not _replay_steps(h, candidate)
    if _stale_replay then return end

    let new_choices = _engine.trim_to_consumed(candidate)
    let new_spans = _engine.get_spans()

    _shrink_last_choices = new_choices
    _shrink_last_spans = new_spans

    match \exhaustive\ _failed_at_step
    | let step: USize =>
      let current_repr = _format_sample_repr(step)
      _engine.accept_shrink(new_choices, new_spans)
      _shrink_failed_repr = current_repr
      _shrink_last_repr = current_repr
      _shrink_last_choices = None
      _shrink_last_spans = None
      _pass = false
    | None =>
      _shrink_last_repr = _format_sample_repr(None)
    end

  fun ref accept_last_shrink() =>
    match (_shrink_last_choices, _shrink_last_spans)
    | (let c: Array[_Choice val] val, let s: Array[_Span val] val) =>
      _engine.accept_shrink(c, s)
      _shrink_failed_repr = _shrink_last_repr
    end

  fun ref shrink_exhausted(): Bool =>
    _shrink_done

  fun ref report() =>
    _engine.report_labels(_logger)
    _engine.report_health_checks(_logger)

  fun ref coverage_passed(): Bool =>
    _engine.check_coverage(_logger)

  fun ref classify(label: String) =>
    if not _shrinking then _engine.classify(label) end

  fun ref tabulate(heading: String, label: String) =>
    if not _shrinking then _engine.tabulate(heading, label) end

  fun ref cover(condition: Bool, label: String, min_pct: F64) =>
    if not _shrinking then _engine.cover(condition, label, min_pct) end

  fun ref target(score: F64, label: String): Bool =>
    if not _shrinking then
      _engine.observe_target(score, label)
    else
      true
    end

  fun ref is_shrinking(): Bool => _shrinking

  fun ref sample_repr(): String =>
    if sample_rejected() then
      _format_sample_repr(_failed_at_step)
    elseif _shrinking then
      _shrink_failed_repr
    else
      _sample_repr_str
    end

  fun ref shrink_reductions(): USize =>
    _engine.shrink_reductions()

  fun ref clear_regression() =>
    if _stale_replay then
      _logger.log("Skipping stale regression for \"" + _prop.name() + "\"")
    end
    _engine.finish_replay(_regression_idx, _regressions.size(), _logger)

  fun ref regression_repr(): String =>
    if not _stale_replay then return _sample_repr_str end
    let reason =
      if _engine.rnd()._replay_exhausted() then
        "missing or mismatched choice"
      else
        "StepReject"
      end
    reason + _format_sample_repr(_failed_at_step)

  fun ref save_regression() =>
    _engine.save_regression(_logger)

  fun ref max_distinct_failures(): USize =>
    _params.max_distinct_failures

  fun ref record_failure(repr: String, shrink_count: USize) =>
    _recorded_failures.push((repr, shrink_count))
    _recorded_choice_seqs.push(_engine.failing_choices())

  fun ref is_duplicate_failure(): Bool =>
    let current = _engine.failing_choices()
    for seq in _recorded_choice_seqs.values() do
      if _ChoiceSeqEq(current, seq) then return true end
    end
    false

  fun ref recorded_failure_count(): USize =>
    _recorded_failures.size()

  fun ref report_all_failures() =>
    for (repr, shrinks) in _recorded_failures.values() do
      _logger.log(
        "Property failed for sample " + repr +
          " (after " + shrinks.string() + " shrinks)", false)
    end
    _logger.log(
      _recorded_failures.size().string() +
        " distinct failures found.", false)

  fun ref save_all_regressions() =>
    var i: USize = 0
    while i < _recorded_choice_seqs.size() do
      try
        _engine.save_regression_for(
          _recorded_choice_seqs(i)?, i, _logger)
      else
        _Unreachable()
      end
      i = i + 1
    end

  fun ref resume_after_failure() =>
    _shrinking = false
    _shrink_done = false
    _shrink_last_choices = None
    _shrink_last_spans = None
    _shrink_last_repr = ""
    _shrink_failed_repr = ""
    _engine.clear_shrink_state()
    _current_sample = _current_sample + 1

  fun _format_sample_repr(failed_step: (USize | None)): String =>
    let s = recover iso String end
    s.append("\n  Seed: ")
    s.append(_params.seed.string())
    s.append("\n  Commands:\n")
    var i: USize = 0
    while i < _cmd_trace.size() do
      s.append("    ")
      s.append((i + 1).string())
      s.append(". ")
      try
        s.append(_cmd_trace(i)?.string())
      else
        _Unreachable()
      end
      s.append("\n")
      i = i + 1
    end
    match failed_step
    | let step: USize =>
      if step < _cmd_trace.size() then
        s.append("  Invariant failure at step ")
        s.append((step + 1).string())
        if _step_errored then s.append("\n") end
      end
      if _step_errored then
        s.append("  Step failure at step ")
        s.append((_cmd_trace.size() + 1).string())
      elseif step == _cmd_trace.size() then
        s.append("  Failure in final_check")
      end
    end
    consume s
