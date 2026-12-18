use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Sender sends values whose own types have a static trace, or none, to a
// parameter whose trace tests the value's run-time type: a heap-boxed U64, a
// U32 (a tagged pointer on 64-bit targets), None, an actor, a tag class, a val
// class and an iso class. Receiver reads every value after each actor has
// collected garbage five times, so each value has to survive collection on
// both sides.

class Foo
  let text: String
  new val create(n: U64) =>
    text = recover val "foo-" + n.string() end

class Bar
  let text: String
  new iso create(n: U64) =>
    text = recover val "bar-" + n.string() end

class Baz

actor Qux

type Msg is (U64 | U32 | None | Foo val | Bar iso | Baz tag | Qux)

actor Receiver
  let _held: Array[(U64 | U32 | None | Foo val | Baz tag | Qux)] =
    Array[(U64 | U32 | None | Foo val | Baz tag | Qux)]
  let _bars: Array[Bar] = Array[Bar]
  var _rounds: USize = 0

  be take(x: Msg) =>
    match consume x
    | let b: Bar iso => _bars.push(consume b)
    | let other: (U64 | U32 | None | Foo val | Baz tag | Qux) =>
      _held.push(other)
    end

  be sent(sender: Sender) =>
    churn(sender)

  be churn(sender: Sender) =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn(sender) else sender.churn(this) end

  be check() =>
    var u64s: U64 = 0
    var u32s: U32 = 0
    var nones: USize = 0
    var foos: USize = 0
    var tags: USize = 0
    var actors: USize = 0

    for h in _held.values() do
      match h
      | let u: U64 => u64s = u64s + u
      | let u: U32 => u32s = u32s + u
      | None => nones = nones + 1
      | let f: Foo val => if f.text.at("foo-") then foos = foos + 1 end
      | let z: Baz tag => tags = tags + 1
      | let q: Qux => actors = actors + 1
      end
    end

    var bars: USize = 0
    for b in _bars.values() do
      if b.text.at("bar-") then bars = bars + 1 end
    end

    let good = (u64s == 4950) and (u32s == 4950) and (nones == 100) and
      (foos == 100) and (tags == 100) and (actors == 100) and (bars == 100)
    @pony_exitcode(if good then 1 else 2 end)

actor Sender
  var _rounds: USize = 0

  be send(r: Receiver) =>
    var i: U64 = 0
    while i < 100 do
      r.take(i)
      r.take(i.u32())
      r.take(None)
      r.take(Foo(i))
      r.take(Bar(i))
      r.take(Baz)
      r.take(Qux)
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
