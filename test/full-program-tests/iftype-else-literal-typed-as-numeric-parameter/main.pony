// F's A can only be U8 or U16. The literal in the else branch takes A's type
// in each instance, so F[U16] returns a U16 7 and G.f[U16] returns 700, which
// doesn't fit in a U8. Expects "3", "7", "1007" and "700".
primitive F[A: (U8 | U16)]
  fun apply(a: A): A =>
    iftype A <: U8 then a else 7 end

primitive G
  fun f[A: (U8 | U16)](a: A): A =>
    let x: A = iftype A <: U8 then a else 700 end
    x

actor Main
  new create(env: Env) =>
    env.out.print(F[U8](3).string())
    env.out.print(F[U16](3).string())
    let x: U16 = F[U16](3)
    env.out.print((x + 1000).string())
    env.out.print(G.f[U16](3).string())
