// A type argument can make a tuple pattern something that can never come out
// of `Any`. The program compiles, and that case never matches.
class \nosupertype\ N

primitive G
  fun m[A: (N val | U32)](a: Any val): Bool =>
    match a
    | (let x: A, let y: U32) => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    env.out.print(G.m[N val]((U32(1), U32(2))).string())
    env.out.print(G.m[U32]((U32(1), U32(2))).string())
