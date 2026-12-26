"""
Regression test for https://github.com/ponylang/ponyc/issues/5741, a Windows
hang.

The tester holds this program's stdin open with nothing written to it until the
program prints the line in stdin-after-stdout.txt. The program runs with one
scheduler thread, subscribes to stdin, and starts a timer. It prints the line
when the timer fires.

On Windows a read of stdin from a pipe used to run in the Stdin actor on a
scheduler thread and not return until the other end wrote a byte or closed. With
one scheduler thread that was the whole program: no timer fired and no other
actor ran. With that bug the program never prints the line, and the test times
out.

The program-args.txt is what gives the program its one scheduler thread, and the
program checks that it got it: with more than one, a tick would prove nothing
about the thread the read is on. It also fails a tick that arrives after stdin
has ended, which is a stdin the tester closed early.
"""
use "runtime_info"
use "time"

use @pony_exitcode[None](code: I32)

actor Main
  let _env: Env
  let _timers: Timers = Timers
  let _schedulers: U32
  var _stdin_ended: Bool = false

  new create(env: Env) =>
    _env = env
    _schedulers = Scheduler.schedulers(SchedulerInfoAuth(env.root))
    @pony_exitcode(1)
    env.input(recover iso _Notify(this) end, 64)
    _timers(Timer(_TickNotify(this), 100_000_000, 100_000_000))

  be stdin_ended() =>
    _stdin_ended = true

  be tick() =>
    if _schedulers != 1 then
      _env.err.print("the program ran with " + _schedulers.string()
        + " scheduler threads, not 1")
    elseif _stdin_ended then
      _env.err.print("stdin ended before the first timer tick")
    else
      @pony_exitcode(0)
    end

    _env.out.>print("ticked").flush()
    _env.input.dispose()
    _timers.dispose()

class _Notify is InputNotify
  let _main: Main

  new iso create(main: Main) =>
    _main = main

  fun ref dispose() =>
    _main.stdin_ended()

class _TickNotify is TimerNotify
  let _main: Main

  new iso create(main: Main) =>
    _main = main

  fun ref apply(timer: Timer, count: U64): Bool =>
    _main.tick()
    false
