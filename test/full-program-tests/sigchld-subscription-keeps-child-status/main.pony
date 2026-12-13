// A program that subscribes to SIGCHLD still gets its StartProcess child's
// exit status (#7465).
//
// The program subscribes to SIGCHLD, raises it, and starts `sh -c 'exit 3'`
// after the handler first runs. It exits with 0 only if the child is
// reported as having exited with 3. The handler waits: without that, the
// program can quiesce and exit before the raised SIGCHLD reaches the handler.
use "backpressure"
use "constrained_types"
use "files"
use "process"
use "signals"

use @pony_exitcode[None](code: I32)

actor Main
  let _env: Env
  var _handler: (SignalHandler | None) = None

  new create(env: Env) =>
    _env = env

    ifdef posix then
      @pony_exitcode(1)
      let auth = SignalAuth(env.root)

      match MakeHandleableSignal(Sig.chld())
      | let sig: HandleableSignal =>
        let h = SignalHandler(auth, _Subscribed(this), sig where wait = true)
        _handler = h
        h.raise(auth)
      | let f: ValidationFailure => None
      end
    end

  be subscribed() =>
    let path = FilePath(FileAuth(_env.root), "/bin/sh")
    let args: Array[String] val = ["sh"; "-c"; "exit 3"]
    let vars: Array[String] val = []

    match StartProcess(StartProcessAuth(_env.root),
      ApplyReleaseBackpressureAuth(_env.root), _Exited(this), path, args, vars)
    | let pm: ProcessMonitor => pm.done_writing()
    | let e: ProcessError => finished(false)
    end

  be finished(exited_with_3: Bool) =>
    if exited_with_3 then
      @pony_exitcode(0)
    end

    match _handler
    | let h: SignalHandler => h.dispose(SignalAuth(_env.root))
    end

class _Subscribed is SignalNotify
  let _main: Main
  var _first: Bool = true

  new iso create(main: Main) =>
    _main = main

  fun ref apply(count: U32): Bool =>
    if _first then
      _first = false
      _main.subscribed()
    end
    true

class _Exited is ProcessNotify
  let _main: Main

  new iso create(main: Main) =>
    _main = main

  fun ref failed(p: ProcessMonitor ref, err: ProcessError) =>
    _main.finished(false)

  fun ref dispose(p: ProcessMonitor ref, status: ProcessExitStatus) =>
    match status
    | let e: Exited => _main.finished(e.exit_code() == 3)
    else
      _main.finished(false)
    end
