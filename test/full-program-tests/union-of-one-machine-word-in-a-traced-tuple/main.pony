// The garbage collector and a message have to read an array of tuples in the
// way that the array stores them. The object comes after a union of one machine
// word in each tuple, so it gets freed if they read the union as a pointer.

use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class val C
  let n: U64

  new val create(n': U64) =>
    n = n'

type OrBox[A: Any #read] is (A | U64 box)
type Tuples is Array[(OrBox[U64], C, (None | (OrBox[U64], C)))]

primitive Fill
  fun apply(): Tuples iso^ =>
    recover
      let tuples = Tuples
      var n: U64 = 0
      while n < 2000 do
        tuples.push((n, C(n), if (n % 2) == 0 then (n, C(n)) else None end))
        n = n + 1
      end
      tuples
    end

primitive Good
  fun apply(tuples: Tuples box): Bool =>
    var good: U64 = 0
    for (n, c, rest) in tuples.values() do
      let rest_good =
        match rest
        | (let m: U64 box, let d: C) => (m == good) and (d.n == good)
        | None => (good % 2) == 1
        end
      if (n == good) and (c.n == good) and rest_good then good = good + 1 end
    end
    good == 2000

// Holds what it got while both actors collect and allocate.
actor Receiver
  let _main: Main
  let _tuples: Tuples val

  new create(main: Main, tuples: Tuples val) =>
    _main = main
    _tuples = tuples
    churn(20)

  be churn(rounds: USize) =>
    let more = Array[C]
    while more.size() < 5000 do more.push(C(999_999)) end
    @pony_triggergc(@pony_ctx())
    if rounds > 0 then churn(rounds - 1) else _main.received(Good(_tuples)) end

actor Main
  let _env: Env
  let _tuples: Tuples = Fill()
  var _own_good: Bool = false
  var _received_good: Bool = false

  new create(env: Env) =>
    _env = env
    Receiver(this, Fill())
    churn(20)

  be churn(rounds: USize) =>
    let more = Array[C]
    while more.size() < 5000 do more.push(C(999_999)) end
    @pony_triggergc(@pony_ctx())
    if rounds > 0 then
      churn(rounds - 1)
    else
      _own_good = Good(_tuples)
      _done()
    end

  be received(good: Bool) =>
    _received_good = good
    _done()

  fun ref _done() =>
    if _own_good and _received_good then _env.exitcode(1) end
