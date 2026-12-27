use "constrained_types"
use "signals"

use @signal[Pointer[None]](signum: I32, handler: Pointer[None])

// Disposing of a signal's last handler as soon as it reports a raise must not
// let that raise reach the disposition put back by the dispose. Each round
// subscribes one SIGINT handler, raises SIGINT through it, and the handler's
// notify returns false, which disposes of it and puts back SIG_DFL. The next
// round starts once the dispose has finished. A raise that the runtime
// reported but left pending past the dispose kills the program with SIGINT.
// Exit code 42 is set only after the last round, so a program that stops
// early fails too.
//
// The program sets SIGINT to SIG_DFL first. If it inherited an ignored
// SIGINT, the dispose would put that ignore back and a pending SIGINT would
// do nothing.
//
// Only on macOS does `SignalRaise` send the signal to the whole process, so
// only there can the signal stay pending for another thread after the runtime
// reports it. One round hits that window only some of the time, so the test
// runs many rounds on macOS. Elsewhere the raising thread takes the signal
// before the raise returns, and a few rounds are enough.
//
// Under a debugger on macOS, the kernel keeps even an ignored signal pending
// for the debugger, so a raise can stay pending past the dispose and this test
// fails. Under a debugger elsewhere, the debugger must pass SIGINT; see
// PASS_THROUGH_SIGNALS in .ci-scripts/run_under_debugger.py.

class _DisposeOnRaise is SignalNotify
  let _main: Main

  new iso create(main: Main) =>
    _main = main

  fun ref apply(count: U32): Bool =>
    false

  fun ref disposed() =>
    _main.round_done()

actor Main
  let _env: Env
  let _rounds: USize =
    ifdef osx then
      20_000
    else
      200
    end
  var _done: USize = 0

  new create(env: Env) =>
    _env = env

    // SIG_DFL is the null handler.
    ifdef posix then
      @signal(Sig.int().i32(), Pointer[None])
    end

    _round()

  be round_done() =>
    _done = _done + 1

    if _done < _rounds then
      _round()
    else
      _env.exitcode(42)
    end

  fun ref _round() =>
    let auth = SignalAuth(_env.root)
    match MakeHandleableSignal(Sig.int())
    | let sig: HandleableSignal =>
      let handler =
        SignalHandler(auth, _DisposeOnRaise(this), sig where wait = true)
      handler.raise(auth)
    | let _: ValidationFailure =>
      _env.exitcode(1)
    end
