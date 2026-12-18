use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed (E, E) tuples as the Any ref member of an (Any ref | Act).
// An actor can't be a tuple, so a match can take the tuple out and read both
// E's fields, and the garbage collector has to keep those fields alive.

class E
  let text: String
  new create(n: U64) => text = recover val "payload-" + n.string() end

actor Act

actor Main
  let _held: Array[(Any ref | Act)] = Array[(Any ref | Act)]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _held.push((E(i), E(i)))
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
      | (let x: E box, let y: E box) =>
        let expected: String = "payload-" + i.string()
        if (x.text == expected) and (y.text == expected) then
          good = good + 1
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
