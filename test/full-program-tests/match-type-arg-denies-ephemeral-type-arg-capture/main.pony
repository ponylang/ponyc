// With A as C iso, g is a G[C iso], and the pattern is a G[C iso^]. Those are
// different types, so the match takes the else.
class C

class G[X: Any #any*]
  var x: X!
  new create(x': X!) => x = consume x'

primitive P
  fun f[A: Any #any](g: G[A] ref): String =>
    match g
    | let h: G[C iso^] ref => "G[C iso^]"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C iso](G[C iso](recover C end)))
