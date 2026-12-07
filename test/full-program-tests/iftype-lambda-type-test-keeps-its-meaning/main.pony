// The lambda's class is outside the iftype, and a type a value is tested
// against keeps naming A there, so `let z: A` matches only an A, not any
// Bar. Expects "matched" and "no match".
trait val Bar
  fun bar(): String

primitive Baz is Bar
  fun bar(): String => "baz"

primitive Qux is Bar
  fun bar(): String => "qux"

primitive P
  fun f[A: Any val](a: A, x: Any val): String =>
    iftype A <: Bar then
      let l =
        {(y: Any val): String =>
          match y
          | let z: A => "matched"
          else
            "no match"
          end
        }
      l(x)
    else
      "not bar"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz, Baz))
    env.out.print(P.f[Baz](Baz, Qux))
