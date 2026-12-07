// Outside the then branch, the then branch's value `a` has the condition's
// type, so a literal in the else branch unifies with that type, as it would
// in an `if`. In F, the
// literal is a U8, and 250 + 10 wraps to 4 when the else branch runs, for
// F[U16]. In G, the literal is a U16, so it is 300 for G.f[U8]. Expects "3",
// "4", "3" and "300".
primitive F[A: (U8 | U16)]
  fun apply(a: A): String =>
    (iftype A <: U8 then a else 250 + 10 end).string()

primitive G
  fun f[A: (U8 | U16)](a: A): String =>
    let y = iftype A <: U16 then a else 300 end
    y.string()

actor Main
  new create(env: Env) =>
    env.out.print(F[U8](3))
    env.out.print(F[U16](3))
    env.out.print(G.f[U16](3))
    env.out.print(G.f[U8](3))
