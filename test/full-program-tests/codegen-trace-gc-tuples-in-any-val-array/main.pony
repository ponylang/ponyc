use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed (E, U64) tuples in an Array[Any val]. The box's descriptor
// has no trace function, so only the Array's element trace, which walks the
// box's elements, keeps each E and the String in its field alive across
// Main's garbage collections.

class val E
  let text: String
  new val create(n: U64) => text = recover val "payload-" + n.string() end

actor Main
  let _held: Array[Any val] = Array[Any val]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _held.push((E(i), i))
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
      match h
      | (let e: E, let n: U64) =>
        if (n == i) and (e.text == ("payload-" + i.string())) then
          good = good + 1
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
