type Id[X] is X

class C[A: Any val]
  fun f(x: Id[A] val): A => x

actor Main
  new create(env: Env) =>
    env.out.print(C[String].f("hello"))
