// Cell[String iso] and Cell[String iso^] give D one compiled f, and only one of
// them selects the f with a default argument. A call that omits the argument
// can't run the other one, so it's an error.
class Cell[A: Any #any]

trait T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x

class D[A: Any #any] is T[A]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(D[Cell[String iso] ref].f().string())
    env.out.print(D[Cell[String iso^] ref].f(1).string())
