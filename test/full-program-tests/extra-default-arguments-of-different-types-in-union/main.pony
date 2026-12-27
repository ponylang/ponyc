// The type argument is a union whose members' methods have parameters of
// different types. The call is checked against a method without a parameter.
interface HasF
  fun f(): String

primitive A
  fun f(x: String = "a"): String => x

primitive B
  fun f(x: U32 = 1): String => x.string()

primitive C
  fun f(): String => "c"

primitive G
  fun apply[T: HasF val](t: T): String => t.f()

primitive P
  fun abc(u: (A | B | C)): String => u.f()
  fun cab(u: (C | A | B)): String => u.f()
  fun acb(u: (A | C | B)): String => u.f()

actor Main
  new create(env: Env) =>
    let u: (A | B) = B
    env.out.print(G[(A | B)](u))
    env.out.print(
      P.abc(A) + P.abc(B) + P.abc(C) + P.cab(A) + P.cab(B) + P.cab(C)
        + P.acb(A) + P.acb(B) + P.acb(C))
