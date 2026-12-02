// T.d's default argument has an error. The object literal in C.m2's default
// argument provides T, and ponyc checks that default when it types m1's call
// to m2. ponyc reports only the error in T.d's default; it doesn't report that
// T.d's default uses itself.
class C
  fun m1(): None => m2()
  fun m2(x: Any val = object val is T end): None => None

trait T
  fun d(y: Any val = U16(1) as Array[U8]): None => None

class D
  fun f(t: T) => t.d()

actor Main
  new create(env: Env) => None
