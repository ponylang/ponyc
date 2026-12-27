// As partial-application-of-type-with-ephemeral-form, for a bare function.
class Cell[A: Any #any*]
primitive D[A: Any #any]
  fun @f(x: U8): U8 => x
  fun @f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x
actor Main
  new create(env: Env) =>
    env.out.print((D[Cell[String iso] ref]~f())().string())
    env.out.print(D[Cell[String iso^] ref].f(1).string())
