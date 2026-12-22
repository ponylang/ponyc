// A default argument is a value for its parameter's declared type, so an
// iftype there is checked one branch at a time: U8(7) is an A where the
// condition holds. Expects "some" and "none".
primitive P
  fun g[A: (U8 | String)](a: A,
    s: (A | None) = iftype A <: U8 then U8(7) else None end): String
  =>
    match s
    | None => "none"
    else
      "some"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.g[U8](1))
    env.out.print(P.g[String]("s"))
