use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed (U64, U64) tuples in an Array[Any val]. The tuples hold
// nothing to trace, so the Array's element trace only visits each box, and
// that visit alone keeps the box alive across Main's garbage collections,
// while each round allocates boxes of the same size with other values.

actor Main
  let _held: Array[Any val] = Array[Any val]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _held.push((i, i * 3))
      i = i + 1
    end
    churn()

  be churn() =>
    let junk = Array[Any val]
    var i: U64 = 0
    while i < 20000 do
      junk.push((U64(7777), U64(8888)))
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
      | (let a: U64, let b: U64) =>
        if (a == i) and (b == (i * 3)) then
          good = good + 1
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
