// D[Cell[String iso]] and D[Cell[String iso^]] differ only in a ^. Only the
// first selects the f with a default argument, so only that one is an I.
class Cell[A: Any #any*]

interface I
  fun f(x: U8 = 1): U8

class D[A: Any #any]
  new create() => None
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x

actor Main
  new create(env: Env) =>
    let i: I = D[Cell[String iso] ref]
    env.out.print(i.f().string())
    env.out.print(D[Cell[String iso^] ref].f(1).string())
