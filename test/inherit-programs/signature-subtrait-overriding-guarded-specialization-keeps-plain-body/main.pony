// V overrides only U's guarded g, so E takes V's guarded g and U's unguarded
// g through V. Expects "7 7 0".
trait U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: U32 val => 1

trait V is U
  fun g[A: Any val](a: A): U8 iftype A <: U32 val => 7

class E is V
  new create() => None

actor Main
  new create(env: Env) =>
    let v: V = E
    env.out.print(E.g[U32](1).string() + " " + v.g[U32](1).string() + " " +
      E.g[U8](1).string())
