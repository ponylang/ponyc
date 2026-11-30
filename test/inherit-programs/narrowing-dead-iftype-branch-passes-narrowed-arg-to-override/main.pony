// Baz gives A as Array[U8] val, so f()'s iftype branch can't run for Baz. The
// branch passes the narrowed x to take(), which Baz overrides. Expects the
// program to compile and print other.
trait Foo[A: Any val]
  fun take(a: A): String
  fun f(x: A): String =>
    iftype A <: Stringable val then take(x) else "other" end
class Baz is Foo[Array[U8] val]
  new create() => None
  fun take(a: Array[U8] val): String => "took"
actor Main
  new create(env: Env) => env.out.print(Baz.f([as U8: 1]))
