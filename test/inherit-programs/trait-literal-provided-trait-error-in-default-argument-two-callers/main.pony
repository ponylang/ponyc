// As trait-literal-provided-trait-error-in-default-argument, with two methods
// that call m2. ponyc reports only T's error, once.
actor Main
  new create(env: Env) =>
    C.m1()
    C.m3()

class C is U

trait U
  fun m1(): None => m2()
  fun m3(): None => m2()
  fun m2(x: Any val = object val is T end): None => None

trait T
  fun t(): U8 => U16(1) as Array[U8]
