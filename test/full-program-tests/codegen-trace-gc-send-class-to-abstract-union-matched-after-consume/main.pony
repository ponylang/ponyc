use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main sends each B val to a (T tag | U iso | U val | None) parameter, and
// Receiver matches a B val out after it consumes the parameter. A U iso^ can
// be matched as val, and B doesn't provide T, so Main's send has to trace each
// B as val. Then Main's garbage collector keeps B's field alive while Receiver
// holds the B.

trait T
trait U

class B is U
  let text: String
  new val create(n: U64) =>
    text = recover val "payload-" + n.string() end

actor Receiver
  let _held: Array[B val] = Array[B val]

  be take(x: (T tag | U iso | U val | None)) =>
    match consume x
    | let b: B val => _held.push(b)
    end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for b in _held.values() do
      if b.text == ("payload-" + i.string()) then good = good + 1 end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)

actor Main
  let _r: Receiver = Receiver
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _r.take(B(i))
      i = i + 1
    end
    churn()

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else _r.check() end
