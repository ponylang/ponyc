// T has an error. An object literal that provides T is an argument of a
// partial application in U.m. ponyc reports only T's error.
trait U
  fun f(x: Any val): None => None
  fun m() => this~f(object val is T end)

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
