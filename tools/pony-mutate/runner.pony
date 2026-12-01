use "backpressure"
use "collections"
use "files"
use "process"
use "time"

use @_unlink[I32](path: Pointer[U8] tag) if windows
use @unlink[I32](path: Pointer[U8] tag) if not windows

actor Runner
  """
  Runs mutation tests: baseline first, then mutants in parallel with
  configurable concurrency. When the baseline writes a coverage file, mutants
  whose coverage counter was zero during the baseline are skipped.
  """
  let _env: Env
  let _binary_path: FilePath
  let _args: Array[String] val
  let _base_vars: Array[String] val
  let _all_mutants: Array[Mutant] val
  var _covered_mutants: Array[Mutant] val
  var _no_coverage_mutants: Array[Mutant] val
  let _num_workers: USize
  let _timeout_multiplier: U64
  let _reporter: Reporter
  let _json_file: (String val | None)
  let _sp_auth: StartProcessAuth
  let _bp_auth: ApplyReleaseBackpressureAuth
  let _timers: Timers
  var _outcomes: Array[MutantOutcome]
  var _next_idx: USize = 0
  var _completed: USize = 0
  var _active: USize = 0
  var _baseline_ns: U64 = 0
  var _old_coverage_left: Bool = false
  var _workers: Array[_Worker tag]

  new create(
    env: Env,
    binary_path: FilePath,
    args: Array[String] val,
    base_vars: Array[String] val,
    mutants: Array[Mutant] val,
    num_workers: USize,
    timeout_multiplier: U64,
    reporter: Reporter,
    json_file: (String val | None) = None,
    do_baseline: Bool = true)
  =>
    """
    Start a mutation test run. Runs the baseline first (unless `do_baseline`
    is false), then dispatches mutants to workers.
    """
    _env = env
    _binary_path = binary_path
    _args = args
    _base_vars = base_vars
    _all_mutants = mutants
    _covered_mutants = mutants
    _no_coverage_mutants = recover val Array[Mutant] end
    _num_workers = num_workers
    _timeout_multiplier = timeout_multiplier
    _reporter = reporter
    _json_file = json_file
    _sp_auth = StartProcessAuth(env.root)
    _bp_auth = ApplyReleaseBackpressureAuth(env.root)
    _timers = Timers
    _outcomes = Array[MutantOutcome]
    _workers = Array[_Worker tag]

    if do_baseline then
      _run_baseline()
    else
      _baseline_ns = 1_000_000_000
      _start_mutants()
    end

  fun ref _run_baseline() =>
    // Remove any old coverage file, so only data from this baseline is used.
    // Use unlink, not FilePath.remove, which empties a directory at the name.
    let cov_path: String val = _binary_path.path + ".coverage"
    ifdef windows then
      @_unlink(cov_path.cstring())
    else
      @unlink(cov_path.cstring())
    end
    _old_coverage_left =
      try
        FileInfo(FilePath(FileAuth(_env.root), cov_path))?
        true
      else
        false
      end

    let notifier = _BaselineNotify(this, Time.nanos())
    let vars = _strip_mutant_id(_base_vars)
    match \exhaustive\ StartProcess(
      _sp_auth,
      _bp_auth,
      consume notifier,
      _binary_path,
      _args,
      vars)
    | let pm: ProcessMonitor =>
      pm.done_writing()
    | let err: ProcessError =>
      _env.err.print(
        "error: cannot start baseline: " + err.string())
      _env.exitcode(_ExitError())
    end

  be _baseline_done(
    exit_code: I32,
    duration_ns: U64,
    child_stdout: String val,
    child_stderr: String val)
  =>
    if exit_code != 0 then
      _env.err.print(
        "error: baseline run failed (exit " + exit_code.string() +
          "). The test suite must pass before mutation testing.")
      _print_baseline_diagnostic(child_stdout, child_stderr)
      _env.exitcode(_ExitError())
      return
    end

    _baseline_ns = duration_ns
    _env.err.print(
      "Baseline passed (" + _format_duration(duration_ns) + ")")

    let cov_path: String val = _binary_path.path + ".coverage"

    if _old_coverage_left then
      _env.err.print("warning: cannot remove old coverage file " + cov_path +
        " (running all mutants)")
    else
      let auth = FileAuth(_env.root)
      match \exhaustive\ CoverageFile.read(cov_path, auth)
      | (let counters: Array[U64] val, CoverageOk) =>
        _filter_by_coverage(counters)
      | (let msg: String val, CoverageError) =>
        _env.err.print("warning: " + msg + " (running all mutants)")
      end
    end

    _start_mutants()

  fun ref _filter_by_coverage(counters: Array[U64] val) =>
    let covered = recover iso Array[Mutant] end
    let uncovered = recover iso Array[Mutant] end
    for m in _all_mutants.values() do
      let idx = m.coverage_counter.usize()
      let hit =
        try counters(idx)? > 0
        else false
        end
      if hit then
        covered.push(m)
      else
        uncovered.push(m)
      end
    end
    _covered_mutants = consume covered
    _no_coverage_mutants = consume uncovered
    if _no_coverage_mutants.size() > 0 then
      _env.err.print(
        "Skipping " + _no_coverage_mutants.size().string() +
          " mutant(s) with no coverage")
    end

  fun ref _start_mutants() =>
    if _covered_mutants.size() == 0 then
      if _all_mutants.size() == 0 then
        _env.err.print("No mutants to run.")
      end
      _finish()
      return
    end

    let timeout_ns = _baseline_ns * _timeout_multiplier
    let n = _num_workers.min(_covered_mutants.size())

    for i in Range[USize].till(0, n) do
      let w =
        _Worker(
          this,
          _binary_path,
          _args,
          _base_vars,
          _sp_auth,
          _bp_auth,
          timeout_ns,
          _timers)
      _workers.push(w)
    end

    for w in _workers.values() do
      _dispatch(w)
    end

  fun ref _dispatch(worker: _Worker tag) =>
    if _next_idx < _covered_mutants.size() then
      try
        let m = _covered_mutants(_next_idx)?
        _next_idx = _next_idx + 1
        _active = _active + 1
        worker.run(m)
      else
        _Unreachable()
      end
    end

  be _result(outcome: MutantOutcome, worker: _Worker tag) =>
    _active = _active - 1
    _completed = _completed + 1
    _outcomes.push(outcome)

    let status =
      match \exhaustive\ outcome.result
      | MutantKilled => "killed"
      | MutantSurvived => "SURVIVED"
      | MutantTimedOut => "timed out"
      | MutantSpawnError => "SPAWN ERROR"
      end
    let m = outcome.mutant
    _env.err.print(
      "[" + _pad(_completed, _covered_mutants.size()) + "/" +
        _covered_mutants.size().string() + "] Mutant " +
        m.id.string() + " (" + m.description() +
        " at " + m.location() + ") " + status + " (" +
        _format_duration(outcome.duration_ns) + ")")

    if _next_idx < _covered_mutants.size() then
      _dispatch(worker)
    elseif _active == 0 then
      _finish()
    end

  fun ref _finish() =>
    _timers.dispose()
    let results: Array[MutantOutcome] iso =
      recover iso
        Array[MutantOutcome]
      end
    for o in _outcomes.values() do
      results.push(o)
    end
    let results': Array[MutantOutcome] val = consume results
    var report_ok = _reporter.report(results', _no_coverage_mutants, _env)
    match _json_file
    | let path: String val =>
      if not StrykerReporter.write_file(
        results', _no_coverage_mutants, path, _env)
      then
        report_ok = false
      end
    end

    if not report_ok then
      _env.exitcode(_ExitError())
      return
    end

    for o in results'.values() do
      if o.result is MutantSpawnError then
        _env.exitcode(_ExitError())
        return
      end
    end

    for o in results'.values() do
      if o.result is MutantSurvived then
        _env.exitcode(_ExitSurvivors())
        return
      end
    end

  fun _strip_mutant_id(vars: Array[String] val): Array[String] val =>
    recover val
      let v = Array[String]
      for s in vars.values() do
        if not s.at("PONY_MUTANT_ID=") then
          v.push(s)
        end
      end
      v
    end

  fun _pad(n: USize, total: USize): String val =>
    let ns: String val = n.string()
    let ts: String val = total.string()
    if ns.size() < ts.size() then
      recover val
        let s = String
        for _ in Range[USize].till(0, ts.size() - ns.size()) do
          s.push(' ')
        end
        s.append(ns)
        s
      end
    else
      ns
    end

  fun _format_duration(ns: U64): String val =>
    let secs = ns.f64() / 1e9
    if secs < 10.0 then
      let tenths = ((secs * 10.0) + 0.5).u64()
      (tenths / 10).string() + "." + (tenths % 10).string() + "s"
    else
      (secs + 0.5).u64().string() + "s"
    end

  fun _print_baseline_diagnostic(
    child_stdout: String val,
    child_stderr: String val)
  =>
    _env.err.print("")
    _env.err.print("Command:")
    let cmd =
      recover val
        let s = String
        for (i, arg) in _args.pairs() do
          if i > 0 then s.push(' ') end
          s.append(arg)
        end
        s
      end
    _env.err.print("  " + cmd)

    _env.err.print("")
    _env.err.print("Environment:")
    let vars = _strip_mutant_id(_base_vars)
    for v in vars.values() do
      _env.err.print("  " + v)
    end

    if child_stdout.size() > 0 then
      _env.err.print("")
      _env.err.print("stdout:")
      _env.err.print(child_stdout)
    end

    if child_stderr.size() > 0 then
      _env.err.print("")
      _env.err.print("stderr:")
      _env.err.print(child_stderr)
    end

class iso _BaselineNotify is ProcessNotify
  let _runner: Runner tag
  let _start_ns: U64
  var _done: Bool = false
  let _stdout_buf: String ref
  let _stderr_buf: String ref

  new iso create(runner: Runner tag, start_ns: U64) =>
    _runner = runner
    _start_ns = start_ns
    _stdout_buf = String
    _stderr_buf = String

  fun ref stdout(process: ProcessMonitor ref, data: Array[U8] iso) =>
    let d: Array[U8] val = consume data
    _stdout_buf.append(d)

  fun ref stderr(process: ProcessMonitor ref, data: Array[U8] iso) =>
    let d: Array[U8] val = consume data
    _stderr_buf.append(d)

  fun ref dispose(
    process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    if _done then return end
    _done = true
    let elapsed = Time.nanos() - _start_ns
    let code: I32 =
      match \exhaustive\ child_exit_status
      | let exited: Exited => exited.exit_code()
      | let signaled: Signaled => -1
      end
    _runner._baseline_done(
      code, elapsed, _stdout_buf.clone(), _stderr_buf.clone())

  fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
    if _done then return end
    _done = true
    let elapsed = Time.nanos() - _start_ns
    _runner._baseline_done(
      -1, elapsed, _stdout_buf.clone(), _stderr_buf.clone())
