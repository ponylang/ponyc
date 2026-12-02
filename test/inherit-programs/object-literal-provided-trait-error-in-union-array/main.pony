// As trait-literal-provided-trait-error-in-union-array, with U a class. ponyc
// reports only T's error.
class U
  fun m(): (Array[T val] | Array[Stringable val]) => [object val is T end]

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
