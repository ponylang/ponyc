// V overrides only U's unguarded g, so E takes U's guarded g through V and
// V's own unguarded g. Expects "1 1 5".
trait U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: U32 val => 1

trait V is U
  fun g[A: Any val](a: A): U8 => 5

class E is V
  new create() => None

actor Main
  new create(env: Env) =>
    let v: V = E
    env.out.print(E.g[U32](1).string() + " " + v.g[U32](1).string() + " " +
      E.g[U8](1).string())
