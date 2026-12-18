use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// A tuple can't provide the trait T, so a boxed (String val, U64) in a
// (T tag | Any val) can only be the Any val member, and a match can take the
// tuple's String out of it. So the garbage collector has to trace the box's
// elements and keep each String alive.

trait T
  fun t(): U8

actor Main
  let _held: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      let a = Array[(T tag | Any val)]
      let s: String val = recover val "payload-" + i.string() end
      a.push((s, i))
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
    for h in _held.values() do
      try
        match h
        | let a: Array[(T tag | Any val)] ref =>
          match a.pop()?
          | (let s: String val, let n: U64) =>
            if s == ("payload-" + n.string()) then good = good + 1 end
          end
        end
      end
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
