use "backpressure"
use "files"
use "process"
use "signals"
use @pony_exitcode[None](code: I32)

// An array that needs more memory than a size can hold must stop the program.
// The program starts itself once for each case, and passes if SIGABRT ends each
// of the children. The number of bytes would wrap around to 0, or to 24 for the
// tuples.

primitive _Cases
  fun apply(name: String) =>
    let max = USize.max_value()
    match name
    | "create" => Array[U64]((max / 8) + 1)
    | "init" => Array[U64].init(0, (max / 8) + 1)
    | "reserve" => Array[U64].reserve((max / 8) + 1)
    | "grow" => Array[U64].init(0, 100).reserve((max / 8) + 1)
    | "undefined" => Array[U64].undefined((max / 8) + 1)
    | "tuples" => Array[(U64, U64, U64)]((max / 2) + 2)
    end

  fun names(): Array[String] val =>
    ["create"; "init"; "reserve"; "grow"; "undefined"; "tuples"]

actor Main
  let _env: Env
  var _left: USize = _Cases.names().size()

  new create(env: Env) =>
    _env = env
    try
      _Cases(env.args(1)?)
    else
      ifdef posix then
        @pony_exitcode(1)
        for name in _Cases.names().values() do _start(name) end
      end
    end

  fun ref _start(name: String) =>
    try
      let program = _env.args(0)?
      match StartProcess(
        StartProcessAuth(_env.root),
        ApplyReleaseBackpressureAuth(_env.root),
        _Notify(this, name),
        FilePath(FileAuth(_env.root), program),
        [program; name],
        // Without this, AddressSanitizer reports the size and exits.
        ["ASAN_OPTIONS=abort_on_error=1"])
      | let err: ProcessError =>
        _env.err.print("StartProcess failed: " + err.string())
      end
    end

  be failed(name: String, err: ProcessError) =>
    _env.err.print(name + ": " + err.string())

  be ended(name: String, status: ProcessExitStatus) =>
    match status
    | Signaled(Sig.abrt()) =>
      _left = _left - 1
      if _left == 0 then @pony_exitcode(0) end
    else
      _env.err.print(name + ": " + status.string())
    end

class _Notify is ProcessNotify
  let _main: Main
  let _name: String

  new iso create(main: Main, name: String) =>
    _main = main
    _name = name

  fun ref failed(process: ProcessMonitor ref, err: ProcessError) =>
    _main.failed(_name, err)

  fun ref dispose(process: ProcessMonitor ref,
    child_exit_status: ProcessExitStatus)
  =>
    _main.ended(_name, child_exit_status)
