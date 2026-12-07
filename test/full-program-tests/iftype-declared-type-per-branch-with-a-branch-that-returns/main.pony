// A branch that returns has no value. In g, the iftype's type is then the
// else branch's A, which fits; in h, only the then branch is checked against
// the declared type. Expects "700", "200", "700" and "3".
primitive G
  fun g[A: (U8 | U16)](a: A, b: A): A =>
    let x: A = iftype A <: U8 then return b else b end
    x

  fun h[A: (U8 | U16)](a: A, b: A): A =>
    let x: A = iftype A <: U8 then a else return b end
    x

actor Main
  new create(env: Env) =>
    env.out.print(G.g[U16](3, 700).string())
    env.out.print(G.g[U8](3, 200).string())
    env.out.print(G.h[U16](3, 700).string())
    env.out.print(G.h[U8](3, 200).string())
