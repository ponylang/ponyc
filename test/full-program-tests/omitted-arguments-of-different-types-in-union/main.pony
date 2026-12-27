// No value has both types of x, but the call leaves x out.
primitive A
  fun f(x: String = "a"): String => x

primitive B
  fun f(x: U32 = 1): String => x.string()

primitive P
  fun ab(u: (A | B)): String => u.f()
  fun ba(u: (B | A)): String => u.f()

actor Main
  new create(env: Env) =>
    env.out.print(P.ab(A) + P.ab(B) + P.ba(A) + P.ba(B))
