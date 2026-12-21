use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main sends 500 boxed (C val, U64) tuples to a Receiver as Any val, and the
// Receiver keeps them in an Array[Any val] across its garbage collections. C
// is embedded at the start of S, so a C can share its address with an S, and
// the walk of each box has to trace the C with pony_traceknown_routed. A walk
// that called pony_traceknown trips that function's assert in a runtime built
// with assertions on. Only the walks keep each C and the String in its field
// alive.

class C
  let text: String

  new create(n: U64) => text = recover val "payload-" + n.string() end

struct S
  embed c: C = C(0)
  var d: U64 = 3

  new create() => None

actor Receiver
  let _held: Array[Any val] = Array[Any val]
  var _rounds: USize = 0

  be take(x: Any val) =>
    _held.push(x)

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | (let c: C val, let n: U64) =>
        if (n == i) and (c.text == ("payload-" + i.string())) then
          good = good + 1
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)

actor Main
  new create(env: Env) =>
    S
    let r = Receiver
    var i: U64 = 0
    while i < 500 do
      let c: C val = recover val C(i) end
      r.take((c, i))
      i = i + 1
    end
    r.churn()
