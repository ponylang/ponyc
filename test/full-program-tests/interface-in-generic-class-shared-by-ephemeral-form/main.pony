// The two Holder types share their code. It makes the type argument of the call
// from its own type parameter, so the compiler sees only one form of T there.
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

primitive P
  fun g[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f()
    else
      0
    end

class Holder[A: Any #any]
  new create() => None
  fun apply(x: T[Cell[A] ref] val): U8 => P.g[T[Cell[A] ref] val](x)

actor Main
  new create(env: Env) =>
    env.out.print(Holder[String iso^].apply(K2).string())
    env.out.print(Holder[String iso].apply(K1).string())
