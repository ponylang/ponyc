// An iftype in a default argument is checked where the default is written
// and copied into each call. Expects "255" and "no".
interface val HasMax
  new val max_value()

primitive P
  fun f[A: HasMax](a: A,
    s: String = iftype A <: U8 then A.max_value().string() else "no" end): String
  =>
    s

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](1))
    env.out.print(P.f[U16](1))
