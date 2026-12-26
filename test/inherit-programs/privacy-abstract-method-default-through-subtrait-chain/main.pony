// g is abstract in lib's T0, and its default uses lib's private _Priv, so it is
// checked in lib. S1 and S2 take g from T0. A call through T0, S1 or S2 that
// omits the argument runs the class's own default: 9 for C, and 8 for D. A
// partial application still has a copy of T0's default, 7 (#4088). This
// package's own _Priv gives 99, so a default looked up in this package would
// print 99. E takes lib's p and q with their defaults, 7 and 8, which use the
// private type and a private method of lib. Expects 9 9 8 9 7 9 7 8 15.
use l = "lib"

primitive _Priv
  fun v(): U8 => 99
  fun _w(): U8 => 98

trait S1 is l.T0

trait S2 is S1
  fun k(): U8 => g()

class C is S2
  fun g(x: U8 = 9): U8 => x

class D is S2
  fun g(x: U8 = 8): U8 => x

class E is l.T1

primitive G
  fun sum[A: l.T1 #read](a: A): U8 => a.p() + a.q()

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
    let t1: l.T1 = E
    env.out.print(t1.p().string())
    env.out.print(t1.q().string())
    env.out.print(G.sum[E](E).string())
