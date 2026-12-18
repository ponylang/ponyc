use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Sender sends each B iso as a U iso to a (T tag | U iso) parameter. Receiver
// can match a B iso out of that parameter, so Sender has to trace each B as
// mutable when it sends it. So Sender's garbage collector keeps B's field alive
// while Receiver holds the B.

trait T
  fun t(): U8
trait U
  fun text(): String

class B is U
  let _text: String
  new create(n: USize) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor Receiver
  let _held: Array[(T tag | U iso)] = Array[(T tag | U iso)]

  be take(x: (T tag | U iso)) =>
    _held.push(consume x)

  be sent(sender: Sender) =>
    sender.churn(this)

  be check() =>
    var good: USize = 0
    var i: USize = _held.size()
    while i > 0 do
      i = i - 1
      try
        match _held.pop()?
        | let b: B iso =>
          if b.text() == ("payload-" + i.string()) then good = good + 1 end
        end
      end
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)

actor Sender
  var _rounds: USize = 0

  be send(r: Receiver) =>
    var i: USize = 0
    while i < 500 do
      let u: U iso = recover iso B(i) end
      r.take(consume u)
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
