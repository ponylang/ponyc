use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed (E val, Any val) tuples in Keeper fields of type
// ((E val, Any val) | None), and each tuple's second element is a boxed
// (U64, U64), which has no element the GC traces. The field's trace walks the
// outer box and visits the inner box without walking it, and has to keep it
// alive across Main's garbage collections.

class val E
  let text: String
  new val create(n: U64) => text = "payload-" + n.string()

class Keeper
  var x: ((E val, Any val) | None)
  new create(x': ((E val, Any val) | None)) => x = x'

actor Main
  let _held: Array[Keeper] = Array[Keeper]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      let inner: Any val = (i, i * 3)
      _held.push(Keeper((E(i), inner)))
      i = i + 1
    end
    churn()

  be churn() =>
    let junk = Array[Any val]
    var i: U64 = 0
    while i < 20000 do
      junk.push((i, i, i))
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for k in _held.values() do
      match k.x
      | (let e: E, (let a: U64, let b: U64)) =>
        if (e.text == ("payload-" + i.string())) and (a == i) and
          (b == (i * 3))
        then
          good = good + 1
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
