// As trait-literal-provided-trait-error-in-default-argument, with T declared
// first, so ponyc checks T before the default argument. ponyc reports only T's
// error.
trait T
  fun t(): U8 => U16(1) as Array[U8]

trait U
  fun m1(): None => m2()
  fun m2(x: Any val = object val is T end): None => None

class C is U

actor Main
  new create(env: Env) => C.m1()
