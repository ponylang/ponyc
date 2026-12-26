// T1 declares f[P: X val, Q: Y val]. T2 provides T1 and gives
// f[Q: X val, P: Y val] a body whose lambda creates its Q, the first parameter.
// Parameters match by position, so T3 can take f from both, and in C the lambda
// must create the first parameter's type, X, whatever it is named. The test
// expects "x".
primitive X
  new create() => None
  fun s(): String => "x"
primitive Y
  new create() => None
  fun s(): String => "y"
trait T1
  fun f[P: X val, Q: Y val](): String
trait T2 is T1
  fun f[Q: X val, P: Y val](): String =>
    let h = {(): String => Q.create().s()}
    h()
trait T3 is (T1 & T2)
class C is T2
  new create() => None
actor Main
  new create(env: Env) =>
    env.out.print(C.f[X, Y]())
