// The compiler accepts any pattern for an unconstrained type parameter. This
// type argument makes the case unsafe: a G val and a G ref have one type at
// run time, so the case could bind a val as a ref.
// The operand is one tuple, whose first element is a union. Without the error,
// the match would take the else branch for a G ref.
class X
class G[A]

primitive P
  fun f[A](x: ((G[X] ref | A), U8)): String =>
    match x
    | (let g: G[X] ref, let n: U8) => "G"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[G[X] val]((G[X], 1)))
