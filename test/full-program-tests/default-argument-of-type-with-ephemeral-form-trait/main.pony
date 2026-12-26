// D[Cell[String iso]] and D[Cell[String iso^]] differ only in a ^. Only the
// first selects the f with a default argument, so each needs its own compiled
// f.
class Cell[A: Any #any*]

trait T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x

class D[A: Any #any] is T[A]
  new create() => None

actor Main
  new create(env: Env) =>
    let b: T[Cell[String iso] ref] = D[Cell[String iso] ref]
    env.out.print(b.f().string())
    let a: T[Cell[String iso^] ref] = D[Cell[String iso^] ref]
    env.out.print(a.f(1).string())
