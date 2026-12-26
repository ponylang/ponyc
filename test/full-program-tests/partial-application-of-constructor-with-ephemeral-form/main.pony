// As partial-application-of-type-with-ephemeral-form, for a constructor. The
// lambda captures nothing.
class Cell[A: Any #any*]
class D[A: Any #any]
  let n: U8
  new create(x: U8) => n = x
  new create(x: U8 = 7) iftype A <: Cell[String iso] ref => n = x
actor Main
  new create(env: Env) =>
    env.out.print((D[Cell[String iso] ref]~create())().n.string())
    env.out.print(D[Cell[String iso^] ref](1).n.string())
