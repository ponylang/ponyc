// D[Cell[String iso]] and D[Cell[String iso^]] differ only in a ^. Only the
// first selects the f with a default argument, so the lambda that omits the
// argument needs the first one's f.
class Cell[A: Any #any*]

trait T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x

class D[A: Any #any] is T[A]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print((D[Cell[String iso] ref]~f())().string())
    env.out.print(D[Cell[String iso^] ref].f(1).string())
