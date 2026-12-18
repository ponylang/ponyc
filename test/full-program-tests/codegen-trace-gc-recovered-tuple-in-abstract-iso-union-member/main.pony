use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Each tuple is boxed with the type (String ref, String ref) and then recovered
// as an Any iso. A tuple can't provide the trait T, so in a (T tag | Any iso)
// it can only be the Any iso member, and a match can take a String out of it as
// iso. So the garbage collector has to trace the box's elements as mutable and
// keep each String alive.

trait T
  fun t(): U8

actor Main
  let _held: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      let a = Array[(T tag | Any iso)]
      let n = i.string()
      let x: Any iso = recover iso
        let r: Any ref = (String .> append("payload-" + n), String)
        r
      end
      a.push(consume x)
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
        | let a: Array[(T tag | Any iso)] ref =>
          match a.pop()?
          | (let s: String iso, _) =>
            if (consume s) == ("payload-" + i.string()) then good = good + 1 end
          end
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
