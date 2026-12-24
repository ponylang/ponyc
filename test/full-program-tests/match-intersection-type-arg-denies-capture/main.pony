// The compiler accepts any pattern for an unconstrained type parameter. This
// type argument makes the operand hold a value as a T1 tag and as a T2 tag,
// and a tag can't be bound as a ref. No value can safely match the case, so
// it is left out, and the match takes the else branch.
trait T1
trait T2
class G is (T1 & T2)

primitive P
  fun f[A](x: (A | None)): String =>
    match x
    | let g: T1 ref => "T1"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[(T1 tag & T2 tag)](G))
