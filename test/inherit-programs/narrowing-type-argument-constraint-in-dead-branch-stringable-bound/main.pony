// G[U8] provides T[Array[U8] val], and m()'s iftype branch names G[A], which
// needs A to be Stringable. m() is checked in T, with A narrowed to Stringable.
// For G, A is an Array, so the branch can't run. Expects "other" and no error.
trait T[A: Any val]
  fun n(): String => "n"
  fun m(): String => iftype A <: Stringable val then G[A].n() else "other" end
class val G[A: Stringable val] is T[Array[A] val]
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(G[U8].m())
