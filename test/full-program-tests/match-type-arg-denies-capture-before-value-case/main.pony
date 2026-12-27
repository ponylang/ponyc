// Neither the first nor the last case is safe for this type argument. Every
// value has the type of the case between them, but its eq can be false, and
// then no case takes the value. The match has no else, so without the errors a
// value would have no case to run.
trait Unequal
  fun eq(that: Any tag): Bool => false
class G is Unequal

primitive P
  fun f[A](x: (G ref | A), other: Unequal box): String =>
    match x
    | let g: G ref => "G"
    | other => "equal"
    | let a: A! => "A"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[G val](G, G))
