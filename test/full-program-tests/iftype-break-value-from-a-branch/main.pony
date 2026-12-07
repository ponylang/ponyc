// A break value from inside an iftype's branch leaves the branch, so the
// loop's type is (U8 | String). Storing a U8 after the loop makes no claim
// about A. With A = String, the match prints "other".
primitive P
  fun f[A: Stringable val](a: A): String =>
    var w = while true do
      iftype A <: U8 then break a else break "s" end
    else
      "s"
    end
    w = U8(200)
    match w
    | let s: String => "string: " + s
    else
      "other"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[String]("a"))
