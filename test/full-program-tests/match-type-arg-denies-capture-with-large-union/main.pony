// A union with 512 tuple alternatives, more than the match check splits, next
// to a G as a val. Leaving the case out would miss a G ref, which the pattern
// can match safely.
class X
class G[A]
type N is (U8 | U16)
type Big is (N, N, N, N, N, N, N, N, N)

primitive P
  fun f[A](x: (A | G[X] ref)): String =>
    match x
    | let g: G[X] ref => "G"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[(Big | G[X] val)](G[X]))
