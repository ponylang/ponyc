// A message to an actor whose behaviour has more parameters, through a type
// parameter and through an interface.
interface tag Short
  be go()

actor A
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be go(x: U8 = 7) => _out.print(x.string())

primitive G
  fun g[T: Short tag](t: T) => t.go()

actor Main
  new create(env: Env) =>
    G.g[A](A(env.out))
    let s: Short = A(env.out)
    s.go()
