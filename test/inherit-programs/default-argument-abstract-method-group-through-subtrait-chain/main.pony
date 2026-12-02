// g is an abstract method group in lib's T0. Each specialization has its own
// default, using lib's private _Priv: 2 for the one guarded by A <: U8, 1 for
// the other. S1 and S2 take the group from T0. A call through either one gets
// the default of the specialization the call selects. C's own defaults are 10
// and 20. Expects 2 1 2.
use l = "lib"

trait S1[A] is l.T0[A]

trait S2[A] is S1[A]

class C[A] is S2[A]
  fun g(x: U8 = 10): U8 => x
  fun g(x: U8 = 20): U8 iftype A <: U8 => x

actor Main
  new create(env: Env) =>
    let a: S2[U8] = C[U8]
    let b: S2[String] = C[String]
    let c: S1[U8] = C[U8]
    env.out.print(a.g().string())
    env.out.print(b.g().string())
    env.out.print(c.g().string())
