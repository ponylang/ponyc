// Foo[A].f calls mk().string() in an iftype A <: Stringable val branch, where
// mk() returns A. An object literal provides Foo[(B2 | None)] and its mk()
// returns a captured B2. The call is allowed in Foo, so f compiles for the
// literal. Expects 7 for B2 = U8, then other for B2 = Array[U8] val.
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class Q[B2: Any val]
  let _b: B2
  new create(b: B2) => _b = b
  fun make(): Foo[(B2 | None)] =>
    let b = _b
    object is Foo[(B2 | None)] fun mk(): B2 => b end
actor Main
  new create(env: Env) =>
    env.out.print(Q[U8](7).make().f())
    env.out.print(Q[Array[U8] val]([as U8: 1]).make().f())
