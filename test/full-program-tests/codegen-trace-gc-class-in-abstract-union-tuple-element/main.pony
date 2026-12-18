use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// A boxed ((T tag | U val), U32) whose first element is a B can be matched with
// (let u: B val, _), because B doesn't provide T. So the garbage collector has
// to trace a B in that element, and keep B's field alive.

trait T
  fun t(): U8
trait U
  fun text(): String

class B is U
  let _text: String
  new val create(n: U64) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor Main
  let _held: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      let a = Array[(None | ((T tag | U val), U32))]
      a.push((B(i), U32(1)))
      _held.push(a)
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
      try
        match h
        | let a: Array[(None | ((T tag | U val), U32))] ref =>
          match a.pop()?
          | (let u: B val, _) =>
            if u.text() == ("payload-" + i.string()) then good = good + 1 end
          end
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
