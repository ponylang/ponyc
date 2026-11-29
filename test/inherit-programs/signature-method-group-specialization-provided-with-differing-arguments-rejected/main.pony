// V overrides only U's unguarded g. E takes U's guarded g as U[String]
// through V and as U[U8] directly, and defines only its own unguarded g.
// Expects the error for the guarded g.
trait U[X: Any val]
  fun g[A: Any val](a: A): String => "u-plain"
  fun g[A: Any val](a: A): String iftype A <: U32 val =>
    iftype X <: String then "X is String" else "X is not String" end

trait V is U[String]
  fun g[A: Any val](a: A): String => "v-plain"

class E is (V & U[U8])
  new create() => None
  fun g[A: Any val](a: A): String => "e-plain"

actor Main
  new create(env: Env) => env.out.print(E.g[U32](1))
