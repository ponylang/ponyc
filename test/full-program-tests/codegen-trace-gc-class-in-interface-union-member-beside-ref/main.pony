use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// A match can't take an Any val out of a (Foo ref | Any val), because the Foo
// ref member is also an Any, and the match would take a Foo ref out as val. It
// can take a Bar val out, because a Bar is never a Foo. So the garbage
// collector has to trace a Bar held as the Any val member, and keep Bar's field
// alive.

class Foo

class Bar
  let _text: String
  new val create(n: U64) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

class Holder
  var x: (Foo ref | Any val)
  new create(x': (Foo ref | Any val)) =>
    x = x'

actor Main
  let _held: Array[Holder] = Array[Holder]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _held.push(Holder(Bar(i)))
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
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h.x
      | let b: Bar val =>
        if b.text() == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
