// The call is on a union of I and a class. A K2 is only an I in it, so the
// default argument of Other doesn't matter for the K2.
class Cell[A: Any #any]

interface val I
  fun f(x: U8 = 1): U8

trait val J
  fun f(x: U8): U8

trait val T[A: Any #any] is J
  fun f(x: U8): U8
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref

class val K1 is T[Cell[String iso] ref]
  new val create() => None
  fun f(x: U8 = 5): U8 => x + 10

class val K2 is T[Cell[String iso^] ref]
  new val create() => None
  fun f(x: U8): U8 => x + 20

class val Other
  new val create() => None
  fun f(x: U8 = 9): U8 => x

primitive P
  fun g[X: J val](x: X): U8 =>
    iftype X <: I val then
      let u: (Other | I val) = x
      u.f()
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.g[T[Cell[String iso^] ref] val](K2).string())
    env.out.print(P.g[T[Cell[String iso] ref] val](K1).string())
