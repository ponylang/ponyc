// The compiler accepts any pattern for an unconstrained type parameter. This
// type argument makes the case unsafe: a G val and a G ref have one type at
// run time, so the case could bind a val as a ref.
// Without the error, the match would take the else branch for a G ref, which
// the pattern can match safely.
class X
class G[A]

primitive P
  fun f[A](x: (G[X] ref | A)): String =>
    match x
    | let g: G[X] ref => "G"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[G[X] val](G[X]))
