// T1 declares f[A] with no body. T2 provides T1 and gives f[B] a body. The type
// parameters differ only in name, so T3 can take f from both, and the test
// expects C to take T2's body and print 3 (#6733).
trait T1
  fun f[A: Stringable val](x: A): String

trait T2 is T1
  fun f[B: Stringable val](x: B): String => x.string()

trait T3 is (T1 & T2)

class C is T2

actor Main
  new create(env: Env) =>
    env.out.print(C.f[U8](3))
