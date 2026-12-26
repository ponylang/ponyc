// As different-default-arguments-in-code-shared-by-ephemeral-form, for two
// types of one interface. The default argument depends on the type argument.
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

interface val G[B: Any val]
  fun f(x: U8 = iftype B <: U8 then 1 else 2 end): U8

primitive P
  fun a[X: J val](x: X): U8 =>
    iftype X <: G[U8] val then
      let i: G[U8] val = x
      i.f()
    else
      0
    end
  fun b[X: J val](x: X): U8 =>
    iftype X <: G[U16] val then
      let i: G[U16] val = x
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
