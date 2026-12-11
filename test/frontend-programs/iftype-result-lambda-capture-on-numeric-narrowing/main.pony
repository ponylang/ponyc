// The lambda captures a as a U8 field, so its class has no type parameter
// and isn't built for F32. Expects "2" and "f".
primitive P
  fun f[A: (U8 | F32)](a: A): String =>
    let l =
      iftype A <: U8 then
        {()(a): String => (a + 1).string()}
      else
        {(): String => "f"}
      end
    l()
actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](1))
    env.out.print(P.f[F32](1.5))
