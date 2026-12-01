// T has an error. An object literal that provides T is the element of an
// array literal that ponyc recovers to iso in U.m. ponyc reports only T's
// error.
trait U
  fun m(): Array[Any val] iso^ => [object val is T end]

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
