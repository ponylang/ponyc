use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed (E, E) tuples in fields of type (Any val | None) and
// (Any ref | None), which trace as an unknown val and an unknown mutable. The
// box's descriptor has no trace function, so only the field's trace, which
// walks the box's elements, keeps each E and the String in its field alive
// across Main's garbage collections.

class E
  let text: String
  new create(n: U64) => text = recover val "payload-" + n.string() end

class KeepVal
  var x: (Any val | None)
  new create(x': (Any val | None)) => x = x'

class KeepRef
  var x: (Any ref | None)
  new create(x': (Any ref | None)) => x = x'

actor Main
  let _vals: Array[KeepVal] = Array[KeepVal]
  let _refs: Array[KeepRef] = Array[KeepRef]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _vals.push(KeepVal(recover val (E(i), E(i)) end))
      _refs.push(KeepRef((E(i), E(i))))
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
    for k in _vals.values() do
      match k.x
      | (let x: E val, let y: E val) =>
        if same(x, y, i) then good = good + 1 end
      end
      i = i + 1
    end
    i = 0
    for k in _refs.values() do
      match k.x
      | (let x: E box, let y: E box) =>
        if same(x, y, i) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 1000 then 1 else 2 end)

  fun same(x: E box, y: E box, i: U64): Bool =>
    let expected: String = "payload-" + i.string()
    (x.text == expected) and (y.text == expected)
