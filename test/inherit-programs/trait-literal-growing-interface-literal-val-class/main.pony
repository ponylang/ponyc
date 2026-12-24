// Interface I[A]'s default m() builds a literal of I[Array[A] val], and class C
// matches I structurally with its own literal.
// The literal provides the I that it lists after `is`. The program also uses
// I[A] itself, and comparing the literal with that leads to larger types at
// each step, so ponyc can't decide it.
interface I[A: Any val]
  fun n(): String => "I"
  fun m(): I[Array[A] val] val => object val is I[Array[A] val] end
class val C
  new val create() => None
  fun n(): String => "C"
  fun m(): I[Array[U8] val] val => object val is I[Array[U8] val] end
actor Main
  new create(env: Env) => env.out.print(C.m().m().n())
