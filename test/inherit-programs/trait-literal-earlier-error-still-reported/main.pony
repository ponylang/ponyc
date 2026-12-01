// As trait-literal-provided-trait-error-in-default-argument, with class E
// declared first. E has an error. ponyc reports E's error and T's error.
class E
  fun e(): U8 => "earlier"

trait U
  fun m1(): None => m2()
  fun m2(x: Any val = object val is T end): None => None

trait T
  fun t(): U8 => U16(1) as Array[U8]

class C is U

actor Main
  new create(env: Env) => C.m1()
