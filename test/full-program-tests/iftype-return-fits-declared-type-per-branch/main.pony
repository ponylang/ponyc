// Each iftype's type is (U8 | A), which isn't an A, but each branch's value
// is an A where that branch runs, so returning it, passing it or binding it
// as an A is accepted, and the taken branch's value is converted to A.
// Expects "3", "201", "700", "700", "700" and "700".
primitive P
  fun f[A: (U8 | U16)](a: A, b: A, first: Bool): A =>
    if first then
      return iftype A <: U8 then a else b end
    end
    if not first then
      return (iftype A <: U8 then b else a end)
    end
    a

  fun take[A: (U8 | U16)](a: A): A => a

  fun g[A: (U8 | U16)](a: A, b: A): A =>
    let x: A = iftype A <: U8 then a else b end
    take[A](iftype A <: U8 then a else x end)

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](3, 201, true).string())
    env.out.print(P.f[U8](3, 201, false).string())
    env.out.print(P.f[U16](700, 3, false).string())
    env.out.print(P.f[U16](3, 700, true).string())
    env.out.print(P.g[U16](3, 700).string())
    env.out.print(P.g[U16](700, 3).string())
