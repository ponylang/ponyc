// The iftype's type is (U8 | String), so storing a U8 in `w` after it
// doesn't store it as an A. With A = String, `w` holds a U8 and the match
// prints "other". Expects "other" and "string: x".
primitive P
  fun f[A: Stringable val](a: A, store: Bool): String =>
    var w = iftype A <: U8 then a else "x" end
    if store then w = U8(200) end
    match w
    | let s: String => "string: " + s
    else
      "other"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[String]("a", true))
    env.out.print(P.f[String]("a", false))
