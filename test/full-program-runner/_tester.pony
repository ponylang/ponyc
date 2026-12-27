use "collections"
use "files"
use "itertools"
use "process"
use "time"
use "backpressure"

primitive _NotStarted
primitive _Building
primitive _Testing
primitive _Succeeded
primitive _Failed

type _TesterStage is (_NotStarted | _Building | _Testing | _Succeeded | _Failed)

actor _Tester
  let _env: Env
  let _timers: Timers
  let _options: _Options
  let _definition: _TestDefinition
  let _notify: _TesterNotify
  var _stage: _TesterStage
  let _timer: Timer tag
  var _stdin_held: Bool = false
  var _direct_lldb: Bool = false
  var _start_ms: U64
  var _end_ms: U64
  var _build_process: (ProcessMonitor | None) = None
  var _test_process: (ProcessMonitor | None) = None
  let _out_buf: String iso = recover String end
  let _err_buf: String iso = recover String end

  new create(
    env: Env,
    timers: Timers,
    options: _Options,
    definition: _TestDefinition,
    notify: _TesterNotify)
  =>
    _env = env
    _timers = timers
    _options = options
    _definition = definition
    _notify = notify

    _stage = _NotStarted
    let timer =
      Timer(
        _TesterTimerNotify(this),
        _options.timeout_s * 1_000_000_000)
    _timer = timer
    _timers(consume timer)
    _start_ms = 0
    _end_ms = 0
    start_building()

  be append_stdout(buf: Array[U8] iso) =>
    _out_buf.append(consume buf)
    _release_stdin()

  be append_stderr(buf: Array[U8] iso) =>
    _err_buf.append(consume buf)

  be start_building() =>
    _notify.print(_definition.name, _Colors.run(_definition.name))

    // find ponyc executable
    let ponyc_file_path =
      try
        _FindExecutable(_env, _options.compiler_path)?
      else
        _shutdown_failed("unable to find executable: " + _options.compiler_path)
        return
      end

    // build args for ponyc
    let args = _get_build_args(ponyc_file_path)

    if _options.verbose then
      let args_join = String
      for arg in args.values() do
        args_join.append(" ")
        args_join.append(arg)
      end
      _notify.print(
        _definition.name,
        _Colors.info(_definition.name + ": building in: " + _definition.path))
      _notify.print(
        _definition.name,
        _Colors.info(_definition.name + ": building:" + args_join))
    end

    // run ponyc to build the test program
    _start_ms = Time.millis()

    _stage = _Building
    let spa = StartProcessAuth(_env.root)
    let bpa = ApplyReleaseBackpressureAuth(_env.root)
    _build_process =
      match \exhaustive\ StartProcess(
        spa,
        bpa,
        _BuildProcessNotify(this),
        ponyc_file_path,
        consume args,
        _env.vars,
        FilePath(FileAuth(_env.root), _definition.path))
      | let pm: ProcessMonitor =>
        pm.done_writing()
        pm
      | let err: ProcessError =>
        _shutdown_failed("unable to start ponyc: " + err.string())
        None
      end

  fun _get_build_args(ponyc_file_path: FilePath): Array[String] val =>
    recover val
      let args = Array[String]
      args.push(ponyc_file_path.path)
      if _options.debug then
        args.push("--debug")
      end
      if _options.thin_lto then
        args.push("--thin-lto")
      end
      if _options.checktree then
        args.push("--checktree")
      end
      if _options.test_lib.size() > 0 then
        args.push("--path=" + _options.test_lib)
      end
      if _options.pony_path.size() > 0 then
        for path in _options.pony_path.split(Path.list_sep()).values() do
          args.push("--path=" + path)
        end
      end
      args.push("--output=" + _options.output)
      args.push(_definition.path)
      args
    end

  be building_exited(status: ProcessExitStatus) =>
    if _stage is _Building then
      match \exhaustive\ _definition.outcome
      | let expected: _ExpectedErrors =>
        _check_compile_errors(expected, status)
      | let _: _Runs =>
        match \exhaustive\ status
        | let exited: Exited =>
          if exited.exit_code() == 0 then
            _start_testing()
          else
            _shutdown_failed("building failed: exited with code " +
              exited.exit_code().string())
          end
        | let signaled: Signaled =>
          _shutdown_failed("building failed: signal " +
            signaled.signal().string())
        end
      end
    end

  fun ref _check_compile_errors(
    expected: _ExpectedErrors,
    status: ProcessExitStatus)
  =>
    """
    Finish a test that must fail to compile. It passes when ponyc exits with
    its error status and the errors on its stderr match the expected ones. Any
    other exit is a failure: exit code 0 means the program compiled, and any
    other code or a signal means the compiler crashed.
    """
    match \exhaustive\ status
    | let exited: Exited =>
      let code = exited.exit_code()
      if code == 0 then
        _shutdown_failed("the program compiled; expected compile errors")
      elseif code != _ponyc_error_status() then
        _shutdown_failed("compiler crashed: exited with code " +
          code.string())
      else
        let test_dir =
          try
            Path.canonical(_definition.path)?
          else
            _definition.path
          end
        let stderr: String val = _err_buf.clone()
        let actual = _CompileErrors.parse_actual(stderr, test_dir)
        match \exhaustive\ _CompileErrors.compare(expected, actual)
        | None => _shutdown_succeeded()
        | let reason: String =>
          _shutdown_failed("compile errors differ: " + reason)
        end
      end
    | let signaled: Signaled =>
      _shutdown_failed("compiler crashed: signal " +
        signaled.signal().string())
    end

  fun _ponyc_error_status(): I32 =>
    """
    The exit code ponyc reports when compilation fails: main() returns -1,
    which a POSIX parent sees as 255.
    """
    ifdef windows then -1 else 255 end

  fun ref _start_testing() =>
    if _stage is _Building then
      let test_fname =
        recover val
          let fname' = String
          fname'.append(Path.join(_options.output, _definition.name))
          ifdef windows then
            fname'.append(".exe")
          end
          fname'
        end

      _out_buf.clear()
      _err_buf.clear()

      // set up environment variables
      var dyld_library_path = ""

      let vars: Array[String val] val =
        recover val
          ifdef osx then
            let vars' = Array[String val](_env.vars.size() + 1)
            var found_dyld_library_path = false
            for v in _env.vars.values() do
              var pushed = false
              if v.contains("DYLD_LIBRARY_PATH") then
                found_dyld_library_path = true
                if not v.contains(_options.test_lib) then
                  dyld_library_path = v + ":" + _options.test_lib
                  vars'.push(dyld_library_path)
                  pushed = true
                end
              end
              if not pushed then vars'.push(v) end
            end
            if not found_dyld_library_path then
              dyld_library_path = "DYLD_LIBRARY_PATH=" + _options.test_lib
              vars'.push(dyld_library_path)
            end
            vars'
          else
            _env.vars
          end
        end

      ifdef osx then
        if _options.verbose then
          for v in vars.values() do
            if v.contains("DYLD_LIBRARY_PATH") then
              _notify.print(
                _definition.name,
                _Colors.info(_definition.name + ": testing: " + v))
            end
          end
        end
      end

      // set up args
      try
        (let executable_file_path: FilePath, let args: Array[String] val) =
          _get_debugger_and_args(test_fname, dyld_library_path)?

        if _options.verbose then
          let arg_join = String
          for arg in args.values() do
            arg_join.append(" ")
            arg_join.append(arg)
          end

          _notify.print(
            _definition.name,
            _Colors.info(_definition.name + ": testing:" + arg_join))
        end

        _stage = _Testing
        let spa = StartProcessAuth(_env.root)
        let bpa = ApplyReleaseBackpressureAuth(_env.root)
        match \exhaustive\ StartProcess(
          spa,
          bpa,
          _TestProcessNotify(this),
          executable_file_path,
          args,
          vars,
          FilePath(FileAuth(_env.root), _definition.path))
        | let process: ProcessMonitor =>
          _test_process = process

          match \exhaustive\ _definition.stdin
          | _StdinClose =>
            process.done_writing()
          | let w: _StdinWrite =>
            _write_stdin_and_close(process, w.data)
          | let _: _StdinAfterStdout =>
            _stdin_held = true
          end
        | let err: ProcessError =>
          _shutdown_failed("unable to start test program: " + err.string())
        end
      else
        _notify.print(
          _definition.name,
          _Colors.err(_definition.name + ": unable to find debugger"))
      end
    end

  fun ref _get_debugger_and_args(test_fname: String, extra_env: String)
    : (FilePath, Array[String] val) ?
  =>
    // A test that says anything about its stdin runs without the debugger. lldb
    // gives the program it launches a terminal for stdin, so the program reads
    // none of what the tester wrote, never reaches the end of stdin, and is not
    // handed the pipe. The cost is no backtrace if one of these tests crashes.
    //
    // A test with an expected-stdout.txt also runs without it: under lldb the
    // captured stdout is lldb's transcript, not the program's output.
    let use_debugger =
      (_options.debugger.size() > 0) and
      (_definition.stdin is _StdinClose) and
      match \exhaustive\ _definition.outcome
      | let runs: _Runs => runs.stdout is None
      | let _: _ExpectedErrors => true
      end

    let result: (FilePath, Array[String] val) =
      recover
        let debugger_args = Array[String]
        let debugger_file_path =
          if use_debugger then
            try
              let debugger_split =
                recover val
                  _options.debugger.clone()
                    .> replace("%20", " ")
                    .> replace("%22", "\"")
                    .split(" ")
                end
              var in_quote = false
              var cur_arg = String
              for fragment in debugger_split.values() do
                if fragment.size() == 0 then continue end

                if in_quote then
                  cur_arg.append(fragment)
                  if fragment(fragment.size() - 1)? == '"' then
                    if (cur_arg(0)? == '"') and
                      (cur_arg(cur_arg.size() - 1)? == '"')
                    then
                      let quoted: String val = cur_arg.clone()
                      ifdef windows then
                        debugger_args.push(quoted)
                      else
                        debugger_args.push(quoted.trim(1, quoted.size() - 1))
                      end
                    else
                      debugger_args.push(cur_arg.clone())
                    end
                    cur_arg.clear()
                    in_quote = false
                  else
                    cur_arg.append(" ")
                  end
                else
                  if fragment.contains("\"") then
                    cur_arg.append(fragment)
                    cur_arg.append(" ")
                    in_quote = true
                  else
                    debugger_args.push(fragment)
                  end
                end
              end
              _FindExecutable(_env, debugger_args(0)?)?
            else
              _shutdown_failed("unable to find debugger: " +
                try debugger_args(0)? else _options.debugger end)
              error
            end
          end

        ifdef osx then
          if extra_env.size() > 0 then
            try
              if debugger_args(debugger_args.size() - 1)? == "--" then
                debugger_args(debugger_args.size() - 1)? = "--one-line"
                debugger_args.push("process launch --environment " + extra_env)
                debugger_args.push("--")
              else
                debugger_args.push("--one-line")
                debugger_args.push("process launch --environment " + extra_env)
              end
            end
          end
        end

        match debugger_file_path
        | let dfp: FilePath =>
          debugger_args.push(test_fname)
          debugger_args.append(_definition.program_args)
          (dfp, debugger_args)
        else
          let args = Array[String]
          args.push(test_fname)
          args.append(_definition.program_args)
          (FilePath(FileAuth(_env.root), test_fname), args)
        end
      end
    _direct_lldb =
      use_debugger and Path.base(result._1.path).lower().at("lldb")
    result

  be building_failed(msg: String) =>
    if _stage is _Building then
      _shutdown_failed("building failed: " + msg)
    end

  be testing_exited(exit_code: I32) =>
    if _stage is _Testing then
      var exit_code' = exit_code
      if _direct_lldb then
        try
          let idx1 = _out_buf.find("exited with status = ")?
          let num = String
          var i = USize.from[ISize](idx1 + 21)
          while _out_buf(i)? != ' ' do
            num.push(_out_buf(i)?)
            i = i + 1
          end
          exit_code' = num.i32()?
        else
          // Some versions of lldb such as lldb 14 don't do "exited with status"
          // but they do do "stop reason =". Unlike with "exited with status",
          // we only get the stop reason if there was an error.
          // We know this impacts lldb 14 and 15. 17 works like earlier lldb
          // versions. We haven't tested with lldb 16.
          try
            let idx1 = _out_buf.find("stop reason =")?
            exit_code' = -1
          end
        end
      end

      match \exhaustive\ _definition.outcome
      | let runs: _Runs =>
        if (exit_code' == runs.exit_code) and _stdin_held then
          _shutdown_failed(
            "exited without printing the line in stdin-after-stdout.txt")
        elseif exit_code' == runs.exit_code then
          match \exhaustive\ runs.stdout
          | let expected: String val =>
            let actual: String val = _LineEnds.normalize(_out_buf.clone())
            if actual == expected then
              _shutdown_succeeded()
            else
              _shutdown_failed("stdout differs from expected-stdout.txt\n" +
                "expected:\n" + expected + "actual:\n" + actual)
            end
          | None =>
            _shutdown_succeeded()
          end
        else
          _shutdown_failed("expected exit code " + runs.exit_code.string() +
            "; actual was " + exit_code'.string())
        end
      | let _: _ExpectedErrors =>
        // A test that expects compile errors stops after building.
        _Unreachable()
      end
    end

  be testing_failed(msg: String) =>
    if _stage is _Testing then
      _shutdown_failed("testing failed: " + msg)
    end

  be timeout() =>
    if (_stage is _Building) or (_stage is _Testing) then
      _shutdown_failed("timed out after " + _options.timeout_s.string() +
        " seconds")
    end

  fun ref _release_stdin() =>
    """
    Write the test's input and close the program's stdin, if the tester is
    holding stdin open and the program has printed the line it waits for.
    """
    match (_test_process, _definition.stdin)
    | (let process: ProcessMonitor, let s: _StdinAfterStdout)
      if _stdin_held and _printed(s.line)
    =>
      _stdin_held = false
      _write_stdin_and_close(process, s.data)
    end

  fun ref _printed(line: String val): Bool =>
    """
    Whether the program has printed `line` as a whole line.
    """
    let out: String val = "\n" + _LineEnds.normalize(_out_buf.clone())
    out.contains("\n" + line + "\n")

  fun ref _write_stdin_and_close(process: ProcessMonitor, data: String val) =>
    if data.size() > 0 then
      process.write(data)
    end

    process.done_writing()

  fun ref _shutdown_succeeded() =>
    if not (_stage is _Succeeded) then
      _end_ms = Time.millis()
      _notify.print(
        _definition.name,
        _Colors.ok(_definition.name + " (" +
          (_end_ms - _start_ms).string() + " ms)"))
      _timers.cancel(_timer)
      _stage = _Succeeded
      _notify.succeeded(_definition.name)
    end

  fun ref _shutdown_failed(msg: String) =>
    if not (_stage is _Failed) then
      _end_ms = Time.millis()

      _notify.print(
        _definition.name,
        _Colors.fail(_definition.name + " (" +
          (_end_ms - _start_ms).string() + " ms): " + msg))

      match _build_process
      | let process: ProcessMonitor =>
        process.dispose()
        _build_process = None
      end
      match _test_process
      | let process: ProcessMonitor =>
        process.dispose()
        _test_process = None
      end

      _dump_io_streams()
      _timers.cancel(_timer)
      _stage = _Failed
      _notify.failed(_definition.name)
    end

  fun ref _dump_io_streams() =>
    if _out_buf.size() > 0 then
      _notify.print(
        _definition.name,
        _definition.name + ": STDOUT:\n" +
          recover val _out_buf.clone() end)
    end
    if _err_buf.size() > 0 then
      _notify.print(
        _definition.name,
        _definition.name + ": STDERR\n" +
          recover val _err_buf.clone() end)
    end
