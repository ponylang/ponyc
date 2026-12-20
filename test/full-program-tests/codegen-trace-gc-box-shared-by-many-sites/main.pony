use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps one boxed (E, U64) tuple in every slot of an Array[Any val] and
// in the field of many Keepers, held as (Foo tag | Any val). One mark reaches
// the box through every slot and every field. The box's descriptor has no
// trace function, so only a walk of its elements keeps its E, and the String
// in E's field, alive across Main's garbage collections.

class Foo

class val E
  let text: String
  new val create(n: U64) => text = recover val "payload-" + n.string() end

class Keeper
  var x: (Foo tag | Any val)
  new create(x': (Foo tag | Any val)) => x = x'

actor Main
  let _slots: Array[Any val] = Array[Any val]
  let _keepers: Array[Keeper] = Array[Keeper]
  var _rounds: USize = 0

  new create(env: Env) =>
    let shared: Any val = (E(7), U64(7))
    var i: USize = 0
    while i < 500 do
      _slots.push(shared)
      _keepers.push(Keeper(shared))
      _keepers.push(Keeper(Foo))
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
    for h in _slots.values() do
      if _good(h) then good = good + 1 end
    end
    for k in _keepers.values() do
      if _good(k.x) then good = good + 1 end
    end
    // 500 slots and 500 of the Keepers hold the box.
    @pony_exitcode(if good == 1000 then 1 else 2 end)

  fun _good(h: (Foo tag | Any val)): Bool =>
    match h
    | (let e: E, let n: U64) =>
      (n == 7) and (e.text == "payload-7")
    else
      false
    end
