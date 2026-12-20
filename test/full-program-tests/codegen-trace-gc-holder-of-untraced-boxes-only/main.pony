use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed (U64, U64) tuples in Keeper fields held as
// ((U64, U64) | Foo ref). No box the field can hold has an element the GC
// traces, so the field's trace only visits the box, and that visit has to
// keep the box alive across Main's garbage collections.

class Foo

class Keeper
  var x: ((U64, U64) | Foo ref)
  new create(x': ((U64, U64) | Foo ref)) => x = x'

actor Main
  let _held: Array[Keeper] = Array[Keeper]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _held.push(Keeper((i, i * 3)))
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
      | (let a: U64, let b: U64) =>
        if (a == i) and (b == (i * 3)) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
