use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Sender sends each B as a (U val | None) to a (T tag | U val | None)
// parameter. Receiver can match a B val out of that parameter, so Sender has to
// trace each B as immutable when it sends it. So Sender's garbage collector
// keeps B's field alive while Receiver holds the B.

trait T
  fun t(): U8
trait U
  fun text(): String

class B is U
  let _text: String
  new val create(n: U64) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor Receiver
  let _held: Array[(T tag | U val | None)] = Array[(T tag | U val | None)]

  be take(x: (T tag | U val | None)) =>
    _held.push(x)

  be sent(sender: Sender) =>
    sender.churn(this)

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | let u: B val =>
        if u.text() == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)

actor Sender
  var _rounds: USize = 0

  be send(r: Receiver) =>
    var i: U64 = 0
    while i < 500 do
      let u: (U val | None) = B(i)
      r.take(u)
      i = i + 1
    end
    r.sent(this)

  be churn(r: Receiver) =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn(r) else r.check() end

actor Main
  new create(env: Env) =>
    Sender.send(Receiver)
