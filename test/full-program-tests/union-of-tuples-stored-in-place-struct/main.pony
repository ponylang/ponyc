// A struct can't be in a union, so the element of the tuple that the union is
// stored as has one capability for all members.

use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

struct S
  var x: U64
  var s: String

  new create(x': U64) =>
    x = x'
    s = recover String.>append("struct ").>append(x'.string()) end

type Mixed is ((S ref, U8) | (S val, U8))
type Tagged is ((S val, U8) | (S tag, U8))

actor Main
  let _out: OutStream
  let _a: Array[Mixed] = _a.create()
  let _t: Array[Tagged] = _t.create()

  new create(env: Env) =>
    _out = env.out
    var i: U64 = 0
    while i < 300 do
      if (i % 2) == 0 then
        _a.push((S(i), 1))
      else
        _a.push((recover val S(i) end, 2))
      end
      _t.push((recover val S(i) end, 3))
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    again(0)

  be again(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 3000 do
      junk.push(recover String.>append("junk").>append(i.string()) end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n < 5 then again(n + 1) else check() end

  fun check() =>
    var i: U64 = 0
    var bad: USize = 0
    for t in _a.values() do
      match t
      | (let s: S box, let k: U8) =>
        if (s.x != i) or (s.s != ("struct " + i.string())) then
          bad = bad + 1
        end
        if k != (if (i % 2) == 0 then 1 else 2 end) then bad = bad + 1 end
      end
      i = i + 1
    end
    _out.print(bad.string() + " " + _t.size().string())
