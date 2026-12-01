// T has an error. The object literal in U.m2's default argument provides T.
// ponyc checks that default when it types m1's call to m2, before it checks
// T. ponyc reports only T's error.
trait U
  fun m1(): None => m2()
  fun m2(x: Any val = object val is T end): None => None

trait T
  fun t(): U8 => U16(1) as Array[U8]

class C is U

actor Main
  new create(env: Env) => C.m1()
