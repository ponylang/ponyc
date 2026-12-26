// A K2 lacks only a default argument for I and for I2, and the code that the
// forms of T share uses it only as an I2. The same goes for K3, S and I. So
// each has the default argument of one interface, whatever order the compiler
// uses.
class Cell[A: Any #any]

interface val I
  fun f(x: U8 = 1): U8
  fun z(): U8

interface val I2
  fun f(x: U8 = 2): U8
  fun y(): U8

trait val J
  fun f(x: U8): U8

trait val T[A: Any #any] is J
  fun f(x: U8): U8
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref
  fun y(): U8 => 0

trait val S[A: Any #any] is J
  fun f(x: U8): U8
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref
  fun z(): U8 => 0

class val K1 is T[Cell[String iso] ref]
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 10

class val L1 is S[Cell[String iso] ref]
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 40

class val K2 is T[Cell[String iso^] ref]
  new val create() => None
  fun f(x: U8): U8 => x + 20
  fun z(): U8 => 0

class val K3 is S[Cell[String iso^] ref]
  new val create() => None
  fun f(x: U8): U8 => x + 30
  fun y(): U8 => 0

primitive P
  fun a[X: J val](x: X): U8 =>
    iftype X <: I2 val then
      let i: I2 val = x
      i.f()
    else
      0
    end
  fun b[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f()
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.a[T[Cell[String iso^] ref] val](K2).string())
    env.out.print(P.a[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.b[S[Cell[String iso^] ref] val](K3).string())
    env.out.print(P.b[S[Cell[String iso] ref] val](L1).string())
