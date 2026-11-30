// S1 provides T0[U8], and C provides S1. A call to f through a value typed as
// S1 runs T0's body with X as U8. Expects "t0 3".
trait T0[X: Stringable val]
  fun f(x: X): String => "t0 " + x.string()

trait S1 is T0[U8]

class C is S1
  new create() => None

actor Main
  new create(env: Env) =>
    let s: S1 = C
    env.out.print(s.f(3))
