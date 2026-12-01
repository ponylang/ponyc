// T has an error. An object literal that provides T is the element of an
// array literal whose element type ponyc picks from a union. ponyc reports
// only T's error.
trait U
  fun m(): (Array[T val] | Array[Stringable val]) => [object val is T end]

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
