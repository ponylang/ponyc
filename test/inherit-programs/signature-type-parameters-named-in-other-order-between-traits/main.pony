// T1 declares f[X, Y]. T2 provides T1 and gives f[Y, X] a body. The parameters
// match by position, so they are one signature: T3 can take f from both, and C
// takes T2's body. The test expects 3 (#6733).
trait T1
  fun f[X: Any val, Y: Any val](x: X, y: Y): U8
trait T2 is T1
  fun f[Y: Any val, X: Any val](x: Y, y: X): U8 => 3
trait T3 is (T1 & T2)
class C is T2
actor Main
  new create(env: Env) => env.out.print(C.f[U8, String](1, "a").string())
