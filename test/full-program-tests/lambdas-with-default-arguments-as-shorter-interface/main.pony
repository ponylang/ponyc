// The type argument is the type of the lambda itself.
primitive Q
  fun f(x: U32 = 7): U32 => x

primitive G
  fun apply[T: {(): U32} #read](t: T): U32 => t()

actor Main
  new create(env: Env) =>
    let l = Q~f()
    env.out.print(G(l).string())
    let m = {(x: U32 = 8): U32 => x }
    env.out.print(G(m).string())
