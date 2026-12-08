// A break value and a literal-typed `if` value inside the then branch don't
// leave it, so they keep the narrowed A: `z: A` takes them. Expects "baz"
// and "baz77".
trait val Bar
  fun bar(): String

class val Baz is Bar
  new val create() => None
  fun bar(): String => "baz"

primitive P
  fun f[A: Any val](a: A): String =>
    iftype A <: Bar then
      let w = while true do break a else a end
      let z: A = w
      z.bar()
    else
      "no"
    end

  fun g[A: Any val](a: A, c: Bool): String =>
    iftype A <: Bar then
      let w = if c then (a, 7) else (a, U8(1)) end
      let z: (A, U8) = w
      let v = while true do break (a, 7) else (a, U8(2)) end
      let y: (A, U8) = v
      z._1.bar() + z._2.string() + y._2.string()
    else
      "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz))
    env.out.print(P.g[Baz](Baz, true))
