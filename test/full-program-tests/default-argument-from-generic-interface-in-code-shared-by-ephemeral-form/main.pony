// As default-argument-in-code-shared-by-ephemeral-form. The default argument
// that runs for the K2 depends on the type argument of the interface.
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

interface val G[B: Any val]
  fun f(x: U8 = iftype B <: U8 then 1 else 2 end): U8

primitive P
  fun g[X: J val](x: X): U8 =>
    iftype X <: G[U16] val then
      let i: G[U16] val = x
      i.f()
    else
      0
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.g[T[Cell[String iso^] ref] val](K2).string() + " "
      + P.g[T[Cell[String iso] ref] val](K1).string())
