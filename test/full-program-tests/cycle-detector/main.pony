use @pony_get_exitcode[I32]()
use @pony_exitcode[None](code: I32)
use "time"

actor Ring
  let _id: U32
  var _next: (Ring | None)

  new create(id: U32, neighbor: (Ring | None) = None) =>
    _id = id
    _next = neighbor

  be set(neighbor: Ring) =>
    _next = neighbor

  be pass(i: USize) =>
    if i > 0 then
      match _next
      | let n: Ring =>
        n.pass(i - 1)
      end
    end

  fun _final() =>
    let i = @pony_get_exitcode()
    @pony_exitcode(i + 1)

actor Watcher
  let _env: Env
  let _num: I32
  var _last: I32 = -1

  let _timers: Timers = Timers
  let _timer: Timer tag

  new create(env: Env, num: I32) =>
    _env = env
    _num = num

    let timer = Timer(WatcherWaker(this), 500_000_000, 500_000_000)
    _timer = timer
    _timers(consume timer)

  be check_done() =>
    // If the cycle detector misses an actor, the count stops below _num and the
    // test times out. The tester then shows the last count.
    let count = @pony_get_exitcode()
    if count != _last then
      _last = count
      _env.out.>print(count.string() + " of " + _num.string() +
        " actors collected").flush()
    end

    if count == _num then
      _timers.cancel(_timer)
      @pony_exitcode(0)
    end

class WatcherWaker is TimerNotify
  let _watcher: Watcher
  new iso create(watcher: Watcher) =>
    _watcher = watcher

  fun ref apply(timer: Timer, count: U64): Bool =>
    _watcher.check_done()
    true

actor Main
  var _ring_size: U32 = 10
  var _ring_count: U32 = 10
  var _pass: USize = 10

  new create(env: Env) =>
    setup_ring()
    Watcher(env, (_ring_size * _ring_count).i32())

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponycdinterval = 10
    rto.ponymaxthreads = 1

  fun setup_ring() =>
    var j: U32 = 0
    while true do
      let first = Ring(1)
      var next = first

      var k: U32 = 0
      while true do
        let current = Ring(_ring_size - k, next)
        next = current

        k = k + 1
        if k >= (_ring_size - 1) then
          break
        end
      end

      first.set(next)

      if _pass > 0 then
        first.pass(_pass)
      end

      j = j + 1
      if j >= _ring_count then
        break
      end
    end
