// Baz gives A as Array[U8] val, so f()'s iftype branch can't run for Baz. The
// branch passes the narrowed x to take(), which Baz also inherits. Expects the
// program to compile and print other.
trait Foo[A: Any val]
  fun take(a: A): String => "took"
  fun f(x: A): String =>
    iftype A <: Stringable val then take(x) else "other" end
class Baz is Foo[Array[U8] val]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Baz.f([as U8: 1]))
