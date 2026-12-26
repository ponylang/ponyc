// Neither the first nor the last case is safe for this type argument. The type
// of the case between them takes every value, but its guard can be false, and
// then no case takes the value. The match has no else, so without the errors a
// value would have no case to run.
class X
class G[A: #any*]

primitive P
  fun f[A](x: (G[X iso^] ref | A), b: Bool): String =>
    match x
    | let g: G[X iso^] ref => "G"
    | let t: Any tag if b => "guarded"
    | let a: A! => "A"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[G[X iso] val](G[X iso^], false))
