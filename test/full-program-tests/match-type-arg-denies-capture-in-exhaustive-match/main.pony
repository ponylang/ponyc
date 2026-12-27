// The compiler accepts any pattern for an unconstrained type parameter. This
// type argument makes both cases unsafe: the first could bind a val as a ref,
// and the second a ref as a val. The match has no else, so without the error a
// value would have no case to run.
class G

primitive P
  fun f[A](x: (G ref | A)): String =>
    match x
    | let g: G ref => "G"
    | let a: A! => "A"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[G val](G))
