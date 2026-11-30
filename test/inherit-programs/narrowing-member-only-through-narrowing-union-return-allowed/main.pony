// Foo[A].f calls mk().string() in an iftype A <: Stringable val branch, where
// mk() returns A. G[A2] provides Foo[(A2 | None)] and its mk() returns
// (A2 | None). The call is allowed in Foo, so f compiles for G. For G[P], A is
// not Stringable, so the else branch runs. Expects other.
primitive P
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
class val G[A2: Any val] is Foo[(A2 | None)]
  new val create() => None
  fun mk(): (A2 | None) => None
actor Main
  new create(env: Env) => env.out.print(G[P].f())
