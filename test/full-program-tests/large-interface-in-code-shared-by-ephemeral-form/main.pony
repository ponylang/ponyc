// As result-without-default-argument-in-code-shared-by-ephemeral-form, but Has
// is so large that the compiler keeps the answers of its checks for later ones.
class Cell[A: Any #any]

interface val I
  fun f(x: U8 = 1): U8

interface val J
  fun f(x: U8): U8

interface val Has
  fun get(): I val
  fun p0(a: U8, b: U8, c: U8, d: U8, e: U8, g: U8, h: U8, i: U8): None
  fun p1(a: U8, b: U8, c: U8, d: U8, e: U8, g: U8, h: U8, i: U8): None
  fun p2(a: U8, b: U8, c: U8, d: U8, e: U8, g: U8, h: U8, i: U8): None
  fun p3(a: U8, b: U8, c: U8, d: U8, e: U8, g: U8, h: U8, i: U8): None

trait val Wide
  fun p0(a: (U8 | None), b: (U8 | None), c: (U8 | None), d: (U8 | None),
    e: (U8 | None), g: (U8 | None), h: (U8 | None), i: (U8 | None)): None
  =>
    None
  fun p1(a: (U8 | None), b: (U8 | None), c: (U8 | None), d: (U8 | None),
    e: (U8 | None), g: (U8 | None), h: (U8 | None), i: (U8 | None)): None
  =>
    None
  fun p2(a: (U8 | None), b: (U8 | None), c: (U8 | None), d: (U8 | None),
    e: (U8 | None), g: (U8 | None), h: (U8 | None), i: (U8 | None)): None
  =>
    None
  fun p3(a: (U8 | None), b: (U8 | None), c: (U8 | None), d: (U8 | None),
    e: (U8 | None), g: (U8 | None), h: (U8 | None), i: (U8 | None)): None
  =>
    None

trait val HasJ
  fun get(): J val

trait val W[A: Any #any] is (HasJ & Wide)
  fun get(): J val
  fun get(): I val iftype A <: Cell[String iso] ref

class val K1 is I
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 10

class val C is J
  new val create() => None
  fun f(x: U8): U8 => x + 30

class val W1 is W[Cell[String iso] ref]
  new val create() => None
  fun get(): I val => K1

class val W2 is W[Cell[String iso^] ref]
  new val create() => None
  fun get(): J val => C

primitive P
  fun nested[X: HasJ val](x: X): U8 =>
    iftype X <: Has val then
      let h: Has val = x
      h.get().f(6)
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.nested[W[Cell[String iso^] ref] val](W2).string())
    env.out.print(P.nested[W[Cell[String iso] ref] val](W1).string())
