// The compiler accepts any pattern for an unconstrained type parameter. This
// type argument makes both cases unsafe: the compiler doesn't tell a G[X iso]
// from a G[X iso^] in a match yet (ponylang/ponyc#8005), so the first could
// bind a val as a ref, and the second a ref as a val. The match has no else, so
// without the error a value would have no case to run.
class X
class G[A: #any*]

primitive P
  fun f[A](x: (G[X iso^] ref | A)): String =>
    match x
    | let g: G[X iso^] ref => "G"
    | let a: A! => "A"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[G[X iso] val](G[X iso^]))
