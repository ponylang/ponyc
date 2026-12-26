// The program uses T[Cell[String iso] ref] and T[Cell[String iso^] ref], and
// only the first one is an I. A class that lacks the default argument for
// another reason, such as C, isn't an I in any code.
class Cell[A: Any #any]
  new val create() => None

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

class val C is J
  new val create() => None
  fun f(x: U8): U8 => x + 30

primitive P
  fun call[X: J val](x: X): U8 => x.f(2)

  fun in_iftype[X: J val](x: X): U8 =>
    iftype X <: I val then
      let i: I val = x
      i.f()
    else
      0
    end

  fun matched(x: Any val): String =>
    match x
    | let i: I val => "I " + i.f().string()
    else
      "no I"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.call[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.call[T[Cell[String iso] ref] val](K1).string() + " "
      + P.call[C](C).string())
    env.out.print(P.in_iftype[T[Cell[String iso] ref] val](K1).string() + " "
      + P.in_iftype[C](C).string())
    env.out.print(P.matched(K1) + ", " + P.matched(C))
