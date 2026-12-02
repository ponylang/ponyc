// T has an error. F.apply's default argument is an object literal that
// provides T. U.m calls F.apply with an array literal, so ponyc checks that
// default while it types the call's arguments. ponyc reports only T's error.
trait U
  fun m(f: F) => f(["a"])

class F
  fun apply(a: Array[String], x: Any val = object val is T end): None => None

trait T
  fun t(): U8 => U16(1) as Array[U8]

actor Main
  new create(env: Env) => None
