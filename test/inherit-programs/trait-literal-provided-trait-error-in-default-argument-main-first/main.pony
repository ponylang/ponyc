// As trait-literal-provided-trait-error-in-default-argument, with Main and C
// declared before the traits. ponyc reports only T's error.
actor Main
  new create(env: Env) => C.m1()

class C is U

trait U
  fun m1(): None => m2()
  fun m2(x: Any val = object val is T end): None => None

trait T
  fun t(): U8 => U16(1) as Array[U8]
