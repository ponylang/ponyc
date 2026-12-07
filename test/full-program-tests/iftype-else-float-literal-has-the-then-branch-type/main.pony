// The else branch's literal 1.5 has the then branch's type outside the
// branch, F32, so for P.f[U8] it is an F32 1.5. Building it as the type
// argument's U8 crashed the compiler. Expects "1.5" and "2.5".
primitive P
  fun f[A: (U8 | F32)](a: A): String =>
    (iftype A <: F32 then a else 1.5 end).string()

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](3))
    env.out.print(P.f[F32](2.5))
