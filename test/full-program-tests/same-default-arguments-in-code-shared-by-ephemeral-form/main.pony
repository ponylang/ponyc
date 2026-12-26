// The code that the two forms of T share uses a K2 as an I and as an I2. Both
// have the default argument None, so one method of K2 can run for both.
class Cell[A: Any #any]

interface val I2
  fun f(x: (U8 | None) = None): U8

interface val I
  fun f(x: (U8 | None) = None): U8

trait val J
  fun f(x: (U8 | None)): U8

trait val T[A: Any #any] is J
  fun f(x: (U8 | None)): U8
  fun f(x: (U8 | None) = 7): U8 iftype A <: Cell[String iso] ref

class val K1 is T[Cell[String iso] ref]
  new val create() => None
  fun f(x: (U8 | None) = 5): U8 => match x | let y: U8 => y + 10 else 10 end

class val K2 is T[Cell[String iso^] ref]
  new val create() => None
  fun f(x: (U8 | None)): U8 => match x | let y: U8 => y + 20 else 20 end

primitive P
  fun a[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f()
    else
      0
    end
  fun b[X: J val](x: X): U8 =>
    iftype X <: I2 val then
      let i: I2 val = x
      i.f()
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.a[T[Cell[String iso^] ref] val](K2).string())
    env.out.print(P.b[T[Cell[String iso^] ref] val](K2).string())
    env.out.print(P.a[T[Cell[String iso] ref] val](K1).string())
    env.out.print(P.b[T[Cell[String iso] ref] val](K1).string())
