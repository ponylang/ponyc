// As trait-literal-provided-trait-error-in-iso-array, with an ordinary type
// error in T. ponyc reports only T's error.
trait U
  fun m(): Array[Any val] iso^ => [object val is T end]

trait T
  fun t(): U8 => "x"

actor Main
  new create(env: Env) => None
