// Pair[Pair[A]] stands for ((A, A), (A, A)), so outside the branch each
// element is a Stringable val. Expects "x" and "no".
type Pair[X] is (X, X)

class val Q
  new val create() => None

primitive P
  fun f[A: Any val](a: A): String =>
    let p: Pair[Pair[A]] = ((a, a), (a, a))
    let r = iftype A <: Stringable val then p else return "no" end
    r._1._1.string()

actor Main
  new create(env: Env) =>
    env.out.print(P.f[String]("x"))
    env.out.print(P.f[Q](Q))
