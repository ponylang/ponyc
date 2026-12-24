// Types that differ only in a ^ inside a type argument share a reach type, and
// (X | Y) and (X | Z) are such types. In (X | Y), Y includes X, so it's stored
// in place. X isn't a subtype of Z, but (X | Z) has to be stored in the same
// way. This uses both in arrays, through garbage collections, and as the
// parameter of a bare lambda.

use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

interface val I1
  fun f(a: U8): U8

interface val I2
  fun f(b: U8): U8

primitive P is (I1 & I2)
  fun f(x: U8): U8 => x

interface val Num
  fun num(): U32

class Cell[A: Any #any]
  let n: U32
  new val create(n': U32) => n = n'
  fun num(): U32 => n

// The ^ is behind several aliases.
class G[A: Any #any]
type Iso1 is G[String iso]
type Iso2 is G[Iso1]
type Iso3 is G[Iso2]
type Eph1 is G[String iso^]
type Eph2 is G[Eph1]
type Eph3 is G[Eph2]

type X is (I2, Cell[Iso3] val)
type Y is (I1, Cell[Iso3] val)
type Z is (I1, Cell[Eph3] val)

class First[A: Any val, B: Any val]
  let q: Array[(A | B)] = q.create()
  fun ref add(a: A) => q.push(a)

class Second[A: Any val, B: Any val]
  let q: Array[(A | B)] = q.create()
  fun ref add(a: A) => q.push(a)

primitive BareFirst[A: Any val, B: Any val]
  fun call(a: A): U32 =>
    let f: @{((A | B)): U32} = @{(q: (A | B)): U32 =>
      match q | (_, let c: Num) => c.num() + 1 else 0 end}
    f(a)

primitive BareSecond[A: Any val, B: Any val]
  fun call(a: A): U32 =>
    let f: @{((A | B)): U32} = @{(q: (A | B)): U32 =>
      match q | (_, let c: Num) => c.num() + 2 else 0 end}
    f(a)

actor Main
  let _out: OutStream
  let _p: Pointer[(X | Z)] = _p.create()
  let _first: First[X, Y] = _first.create()
  let _second: Second[X, Z] = _second.create()

  new create(env: Env) =>
    _out = env.out
    let x: X = (P, Cell[Iso3](7))
    _out.print(BareFirst[X, Y].call(x).string())
    _out.print(BareSecond[X, Z].call(x).string())

    // An array of Y, also as an array of the union.
    let y = Array[Y]
    let union: Array[(X | Y)] = y
    union.push(x)
    try _out.print(y(0)?._2.num().string()) end

    var i: U32 = 0
    while i < 40 do
      _first.add((P, Cell[Iso3](i)))
      _second.add((P, Cell[Iso3](i)))
      i = i + 1
    end
    check("before")
    @pony_triggergc(@pony_ctx())
    again()

  be again() => check("after")

  fun check(s: String) =>
    var good: USize = 0
    for (j, v) in _first.q.pairs() do
      match v
      | (let i: I1, let c: Num) =>
        if (i.f(1) == 1) and (c.num().usize() == j) then good = good + 1 end
      end
    end
    for (j, v) in _second.q.pairs() do
      match v
      | (let i: I1, let c: Num) =>
        if (i.f(1) == 1) and (c.num().usize() == j) then good = good + 1 end
      end
    end
    _out.print(s + " " + good.string())
