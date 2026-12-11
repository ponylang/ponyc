// A partial application's result type names the narrowed A, which the
// lambda's class has as A, so p() is an A. Expects "x" and "no".
class val Q
  new val create() => None

primitive Id
  fun id[T: Any val](t: T): T => t

primitive P
  fun f[A: Any val](a: A): String =>
    iftype A <: Stringable val then
      let p = Id~id[A](a)
      let r: A = p()
      r.string()
    else
      "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[String]("x"))
    env.out.print(P.f[Q](Q))
