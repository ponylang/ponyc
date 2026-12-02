// An object literal in an iso array literal in U.m has an error in its own
// body. ponyc reports only that error.
trait U
  fun m(): Array[Any val] iso^ => [object val fun t(): U8 => U16(1) as Array[U8] end]

actor Main
  new create(env: Env) => None
