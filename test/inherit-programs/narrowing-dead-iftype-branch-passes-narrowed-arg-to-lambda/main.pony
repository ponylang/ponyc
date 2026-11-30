// Baz gives A as Array[U8] val, so f()'s iftype branch can't run for Baz. The
// branch passes the narrowed x to the lambda parameter g. Expects the program
// to compile and print other.
primitive Sink
  fun apply(a: Array[U8] val): String => "sunk"
trait Foo[A: Any val]
  fun f(x: A, g: {(A): String} val): String =>
    iftype A <: Stringable val then g(x) else "other" end
class Baz is Foo[Array[U8] val]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Baz.f([as U8: 1], {(a: Array[U8] val): String => "g"}))
