// Interface T[A]'s default m() builds a literal of T[Array[A] val], and Main
// assigns a ref class C to T[U8] structurally.
// The literal inherits every method of the interface that it lists after
// `is`, so it provides that interface.
// Expects "C".
interface T[A: Any val]
  fun n(): String => "n"
  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end
class C
  fun n(): String => "C"
  fun m(): T[Array[U8] val] val => object val is T[Array[U8] val] end
actor Main
  new create(env: Env) => let t: T[U8] = C; env.out.print(t.n())
