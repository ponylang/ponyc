// Objects that are only reachable through a union of tuples that is stored in
// place, across actors and garbage collections. The strings are made at run
// time, so a freed one gets overwritten.

use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

interface val I1
  fun f(): String
interface val I2
  fun f(): String
  fun g(): String

primitive Text
  fun apply(what: String, n: USize): String =>
    recover String.>append(what).>append(n.string()) end

class val One is I1
  let s: String
  new val create(n: USize) => s = Text("one ", n)
  fun f(): String => s
class val Two is I2
  let s: String
  new val create(n: USize) => s = Text("two ", n)
  fun f(): String => s
  fun g(): String => s

class Box
  var s: String ref
  new create(n: USize) => s = String.>append("box ").>append(n.string())

type T is ((I2, USize) | (I1, USize))
type R is ((Box ref, USize) | (Box val, USize))
type G[A: Any #any, B: Any #any] is ((A, USize) | (B, USize))

actor Garbage
  be make(n: USize) =>
    var i: USize = 0
    while i < n do
      let x = String.>append("garbage garbage ").>append(i.string())
      if x.size() == 0 then @pony_triggergc(@pony_ctx()) end
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())

actor Holder
  let _main: Main
  let _a: Array[T] = _a.create()
  let _b: Array[(I1, USize)]
  let _r: Array[R] = _r.create()
  let _f: G[I2, I1]
  new create(main: Main) =>
    _main = main
    _b = _a
    _f = (Two(1000), 1000)
    var i: USize = 0
    while i < 200 do
      _r.push(
        if (i % 2) == 0 then (Box(i), i) else (recover val Box(i) end, i) end)
      i = i + 1
    end
  be take(t: T) => _a.push(t); @pony_triggergc(@pony_ctx())
  be take_all(ts: Array[T] val) =>
    for t in ts.values() do _b.push(t) end
    @pony_triggergc(@pony_ctx())
  be take_plain(t: (I1, USize)) => _b.push(t)
  be check(round: USize) =>
    var i: USize = 0
    let junk = Array[String]
    while i < 2000 do
      junk.push(Text("junk ", i))
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    var bad: USize = 0
    for t in _a.values() do
      (let i', let n) = match t | (let x: I1, let n': USize) => (x.f(), n') end
      if (i' != Text("one ", n)) and (i' != Text("two ", n)) then
        bad = bad + 1
      end
    end
    for t in _r.values() do
      match t | (let b: Box box, let n: USize) =>
        if b.s != ("box " + n.string()) then bad = bad + 1 end
      end
    end
    match _f
    | (let x: I1, let n: USize) =>
      if x.f() != "two 1000" then bad = bad + 1 end
    end
    _main.result(round, _a.size(), bad)

actor Main
  let _env: Env
  var _ok: USize = 0
  new create(env: Env) =>
    _env = env
    let h = Holder(this)
    let g = Garbage
    var i: USize = 0
    while i < 300 do
      h.take(if (i % 3) == 0 then (One(i), i) else (Two(i), i) end)
      if (i % 50) == 0 then g.make(1000); h.check(i) end
      i = i + 1
    end
    let ts: Array[T] iso = recover Array[T] end
    while i < 600 do
      ts.push(if (i % 3) == 0 then (One(i), i) else (Two(i), i) end)
      i = i + 1
    end
    h.take_all(consume ts)
    @pony_triggergc(@pony_ctx())
    while i < 700 do h.take_plain((One(i), i)); i = i + 1 end
    g.make(10000)
    h.check(i)
    h.check(i + 1)
  be result(round: USize, size: USize, bad: USize) =>
    if bad > 0 then
      _env.out.print("BAD round " + round.string() + " " + bad.string())
    else
      _ok = _ok + 1
    end

    if round == 701 then
      _env.out.print("ok " + _ok.string() + " size " + size.string())
    end
