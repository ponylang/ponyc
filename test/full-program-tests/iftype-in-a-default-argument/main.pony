// An iftype in a default argument is checked where the default is written
// and copied into each call. Expects "3" and "no".
primitive P
  fun f[A: (U8 | U16)](a: A,
    s: String = iftype A <: U8 then A(3).string() else "no" end): String
  =>
    s

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](1))
    env.out.print(P.f[U16](1))
