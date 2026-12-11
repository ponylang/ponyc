use "time"

use @pony_active_schedulers[U32]()
use @pony_schedulers[U32]()
use @pony_scheduler_index[I32]()

actor Main
  """
  The 20 ms timer makes a busy scheduler hold a second runnable actor
  for a moment, so that scheduler asks a passive thread for help, and that
  thread finds nothing to do. The timer that never fires keeps the ASIO
  thread noisy for the whole run, so scheduler 0 can stay passive.
  """
  let _timers: Timers = Timers
  let _blips: Timer tag

  new create(env: Env) =>
    let blips = Timer(_BlipNotify(Blip), 20_000_000, 20_000_000)
    _blips = blips
    _timers(consume blips)
    _timers(Timer(_NeverNotify, 3_600_000_000_000))
    Busy(env, this)

  be stop_blips() =>
    _timers.cancel(_blips)

  be finished() =>
    _timers.dispose()

class _BlipNotify is TimerNotify
  let _blip: Blip

  new iso create(blip: Blip) =>
    _blip = blip

  fun ref apply(timer: Timer, count: U64): Bool =>
    _blip.blip()
    true

class _NeverNotify is TimerNotify

actor Blip
  """
  The short-lived second actor each timer fire makes runnable.
  """
  be blip() =>
    None

actor Busy
  """
  Always runnable. Runs the phases on its own runs, so the check adds no
  other actor to schedule.
  """
  let _env: Env
  let _main: Main
  embed _spinners: Array[Spinner] = _spinners.create()
  var _phase: _Phase = _Asking
  var _start: U64
  var _spread_to: I32 = 0

  new create(env: Env, main: Main) =>
    _env = env
    _main = main
    _start = Time.millis()
    if @pony_schedulers() < 2 then
      _env.out.print("SKIPPED: one scheduler, nothing to scale up to")
      _main.finished()
    else
      run()
    end

  be run() =>
    """
    Advances the phase when its condition or time limit is met, then sends
    itself the next run, so this actor stays runnable.
    """
    let now = Time.millis()
    let elapsed = now - _start

    match \exhaustive\ _phase
    | _Asking =>
      // Two seconds of asks, each to a thread that finds nothing, mark
      // every passive thread.
      if elapsed > 2_000 then
        _main.stop_blips()
        _next(_Settling, now)
      end
    | _Settling =>
      // The Timers ASIO event, still set for the cancelled timer's next
      // fire, fires once more. Let that pass.
      if elapsed > 200 then
        _next(_OnSchedulerZero, now)
      end
    | _OnSchedulerZero =>
      // A passive scheduler 0 wakes itself for the cycle detector and
      // would steal the work without being asked, so the check is
      // meaningful only when this actor is on scheduler 0 and every other
      // scheduler is passive.
      if (@pony_scheduler_index() == 0) and
        (@pony_active_schedulers() == 1)
      then
        var i: U32 = 0
        while i < (@pony_schedulers() * 4) do
          _spinners.push(Spinner(this))
          i = i + 1
        end
        _next(_Spreading, now)
      elseif elapsed > 3_000 then
        _env.out.print("SKIPPED: the busy actor never ran on scheduler 0 " +
          "alone (" + @pony_schedulers().string() + " schedulers)")
        _finish()
        return
      end
    | _Spreading =>
      if _spread_to != 0 then
        _env.out.print("PASSED: a spinner ran on scheduler " +
          _spread_to.string() + " " + elapsed.string() + " ms after the " +
          "work arrived (" + @pony_schedulers().string() + " schedulers)")
        _finish()
        return
      elseif elapsed > 2_000 then
        _env.out.print("FAILED: every spinner ran on scheduler 0 for " +
          "2000 ms; " + @pony_active_schedulers().string() +
          " active scheduler(s) of " + @pony_schedulers().string())
        _env.exitcode(1)
        _finish()
        return
      end
    end

    run()

  be spread(index: I32) =>
    """
    A spinner ran on a scheduler other than 0.
    """
    if _spread_to == 0 then
      _spread_to = index
    end

  fun ref _next(phase: _Phase, now: U64) =>
    _phase = phase
    _start = now

  fun ref _finish() =>
    for s in _spinners.values() do
      s.stop()
    end
    _main.finished()

actor Spinner
  """
  Parallel work: busy rounds until told to stop. Tells `Busy` the first
  time it runs on a scheduler other than 0.
  """
  let _busy: Busy
  var _stopped: Bool = false
  var _reported: Bool = false
  var _acc: U64 = 1

  new create(busy: Busy) =>
    _busy = busy
    spin()

  be spin() =>
    """
    One busy round, then the next unless stopped.
    """
    let index = @pony_scheduler_index()
    if (index != 0) and (not _reported) then
      _reported = true
      _busy.spread(index)
    end

    var i: U64 = 0
    var acc: U64 = _acc
    while i < 100_000 do
      acc = (acc * 6364136223846793005) + 1442695040888963407
      i = i + 1
    end
    // Kept, so an optimizing build can't drop the loop.
    _acc = acc
    if not _stopped then
      spin()
    end

  be stop() =>
    _stopped = true

primitive _Asking
primitive _Settling
primitive _OnSchedulerZero
primitive _Spreading

type _Phase is (_Asking | _Settling | _OnSchedulerZero | _Spreading)
