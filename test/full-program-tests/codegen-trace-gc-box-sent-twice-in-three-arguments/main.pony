use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main sends one boxed (E, U64) tuple to a Receiver in three arguments of
// one behaviour, typed Any val, Any val and (Foo tag | Any val), and sends it
// again in a second message right after. The two Any val arguments trace the
// box with one key. No other pair goes into the runtime's cache between them,
// so the second one finds the pair and skips the walk, whichever slots the
// pairs hash to. The (Foo tag | Any val) argument uses another key and walks
// the box. E is a val with a String field, and Main allocates the box, E and
// the String. Main keeps no reference and collects its own heap. The Receiver
// keeps all six references, collects its own heap, and then reads the
// elements. They stay alive only if each message traced them.

class Foo

class val E
  let text: String

  new val create(n: U64) => text = recover val "payload-" + n.string() end

actor Receiver
  let _kept: Array[(Foo tag | Any val)] = Array[(Foo tag | Any val)]
  var _rounds: USize = 0

  be take(a: Any val, c: Any val, b: (Foo tag | Any val)) =>
    _kept.push(a)
    _kept.push(c)
    _kept.push(b)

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
    for h in _kept.values() do
      match h
      | (let e: E, let n: U64) =>
        if (n == 7) and (e.text == "payload-7") then good = good + 1 end
      end
    end
    @pony_exitcode(if good == 6 then 1 else 2 end)

actor Main
  let _receiver: Receiver = Receiver
  var _rounds: USize = 0

  new create(env: Env) =>
    _send()
    churn()

  fun _send() =>
    let shared: Any val = (E(7), U64(7))
    _receiver.take(shared, shared, shared)
    _receiver.take(shared, shared, shared)

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else _receiver.churn() end
