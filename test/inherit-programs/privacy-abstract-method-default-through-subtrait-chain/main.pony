// g is abstract in lib's T0, and its default uses lib's private _Priv. S1 and
// S2 take g from T0, so each call through T0, S1 or S2 that uses the default
// gets T0's, 7: a direct call, a call in S2's k, and a partial application.
// C's own g, called directly, uses C's default, 9. This package's own _Priv
// gives 99, so a default looked up in this package would print 99. Expects
// 7 7 7 7 7 9.
use l = "lib"

primitive _Priv
  fun v(): U8 => 99

trait S1 is l.T0

trait S2 is S1
  fun k(): U8 => g()

class C is S2
  fun g(x: U8 = 9): U8 => x

class D is S2
  fun g(x: U8): U8 => x

actor Main
  new create(env: Env) =>
    let t0: l.T0 = C
    let s1: S1 = C
    let s2: S2 = D
    let partial = s2~g()
    env.out.print(t0.g().string())
    env.out.print(s1.g().string())
    env.out.print(s2.g().string())
    env.out.print(C.k().string())
    env.out.print(partial().string())
    env.out.print(C.g().string())
