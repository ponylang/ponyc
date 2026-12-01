// T has an error. An object literal that provides T is the operand of
// addressof in U.m. ponyc reports only T's error.
trait U
  fun m() => addressof object val is T end

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
