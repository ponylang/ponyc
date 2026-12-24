// Interface I[A]'s default m() builds a literal of I[Array[A] val]. G[A]
// overrides m() with a named class.
// The literal provides the I that it lists after `is`. The program also uses
// I[A] itself, and comparing the literal with that leads to larger types at
// each step, so ponyc can't decide it.
interface I[A: Any val]
  fun n(): String => "n"
  fun m(): I[Array[A] val] val => object val is I[Array[A] val] end
class val G[A: Any val] is I[A]
  new val create() => None
  fun m(): I[Array[A] val] val => G[Array[A] val]
  fun n(): String => "G"
actor Main
  new create(env: Env) => env.out.print(G[U8].m().m().n())
