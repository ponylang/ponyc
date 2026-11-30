// Baz fills In with U8, so describe()'s iftype In <: String branch, which
// calls x.size(), can't run for Baz. Expects "other". describe() is checked
// in Foo with In narrowed to String: no error, though U8 has no size().
trait Foo[In: Any val]
  fun describe(x: In): String =>
    iftype In <: String then x.size().string() else "other" end
class Baz is Foo[U8]
actor Main
  new create(env: Env) => env.out.print(Baz.describe(3))
