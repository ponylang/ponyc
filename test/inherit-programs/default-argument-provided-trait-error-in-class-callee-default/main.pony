// As trait-literal-provided-trait-error-in-callee-default, with U a class.
// ponyc reports only T's error.
class U
  fun m(f: F) => f(["a"])

class F
  fun apply(a: Array[String], x: Any val = object val is T end): None => None

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
