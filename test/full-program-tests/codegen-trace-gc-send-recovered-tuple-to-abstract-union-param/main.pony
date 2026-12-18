use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Sender sends each tuple as an Any val to a (T tag | Any val) parameter. Each
// tuple is boxed with the type (String ref, String ref) and then recovered as
// val. A tuple can't provide the trait T, so Receiver can match its Strings out
// as val, and Sender has to trace each tuple's elements when it sends it. So
// Sender's garbage collector keeps the Strings alive while Receiver holds the
// tuple.

trait T
  fun t(): U8

actor Receiver
  let _held: Array[(T tag | Any val)] = Array[(T tag | Any val)]

  be take(x: (T tag | Any val)) =>
    _held.push(x)

  be sent(sender: Sender) =>
    sender.churn(this)

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | (let s: String val, let e: String val) =>
        if s == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)

actor Sender
  var _rounds: USize = 0

  be send(r: Receiver) =>
    var i: U64 = 0
    while i < 500 do
      let n = i.string()
      let x: Any val = recover val
        let t: Any ref = (String .> append("payload-" + n), String)
        t
      end
      r.take(x)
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
