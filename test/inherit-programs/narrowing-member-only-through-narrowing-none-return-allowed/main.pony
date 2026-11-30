// Foo[A].f calls mk().foo() in an iftype A <: HasFoo val branch, where mk()
// returns A. G[B] provides Foo[(B | None)] and its mk() returns None. The call
// is allowed in Foo, so f compiles for G. For G[U8], A is not a HasFoo, so the
// else branch runs. Expects other.
interface HasFoo
  fun foo(): String
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: HasFoo val then mk().foo() else "other" end
class val G[B: Any val] is Foo[(B | None)]
  new val create() => None
  fun mk(): None => None
actor Main
  new create(env: Env) => env.out.print(G[U8].f())
