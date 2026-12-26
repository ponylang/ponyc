"""
Regression test for https://github.com/ponylang/ponyc/issues/5741, a Windows
hang.

The tester holds this program's stdin open with nothing written to it until the
program prints the line in stdin-after-stdout.txt. The program subscribes to
stdin, and on its first timer tick disposes of the input. It prints the line
when its notifier is disposed of.

Disposing of stdin has to reach the notifier while the program is still waiting
for input. On Windows a read of stdin from a pipe used to run in the Stdin actor
on a scheduler thread and not return until the other end wrote a byte or closed,
so the dispose sent to Stdin waited in its queue behind the read. With that bug
the program never prints the line, and the test times out.

Stdin also disposes of a notifier when stdin ends, so the program fails a
disposal that arrives before it asked for one: that is a stdin the tester closed
early, and it would pass this test for the wrong reason.
"""
use "time"

use @pony_exitcode[None](code: I32)

actor Main
  let _env: Env
  let _timers: Timers = Timers
  var _asked: Bool = false

  new create(env: Env) =>
    _env = env
    @pony_exitcode(1)
    env.input(recover iso _Notify(this) end, 64)
    _timers(Timer(_TickNotify(this), 100_000_000, 100_000_000))

  be tick() =>
    _asked = true
    _env.input.dispose()

  be disposed() =>
    if _asked then
      @pony_exitcode(0)
    else
      _env.err.print("stdin ended before the program disposed of it")
    end

    _env.out.>print("disposed").flush()
    _timers.dispose()

class _Notify is InputNotify
  let _main: Main

  new iso create(main: Main) =>
    _main = main

  fun ref dispose() =>
    _main.disposed()

class _TickNotify is TimerNotify
  let _main: Main

  new iso create(main: Main) =>
    _main = main

  fun ref apply(timer: Timer, count: U64): Bool =>
    _main.tick()
    true
