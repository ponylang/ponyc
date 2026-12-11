// A consumed iso narrowing is written outside the branch as the condition's
// type with the narrowing's capability and ephemerality, Stringable iso^, so
// the tuple can take it. Expects "x".
primitive P
  fun f[A: Any iso](a: A): String =>
    let t: (Stringable iso, U8) =
      (iftype A <: Stringable iso then consume a else recover String end end, 1)
    (let s, let n) = consume t
    s.string()

actor Main
  new create(env: Env) =>
    env.out.print(P.f[String iso](recover String.>append("x") end))
