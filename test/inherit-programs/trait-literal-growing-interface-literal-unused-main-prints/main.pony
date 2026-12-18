// Interface T[A]'s default m() builds a literal of T[Array[A] val], and nothing
// uses T.
// The literal inherits every method of the interface that it lists after
// `is`, so it provides that interface.
// Expects "ok".
interface T[A: Any val]
  fun n(): String => "n"
  fun m(): T[Array[A] val] val => object val is T[Array[A] val] end
actor Main
  new create(env: Env) => env.out.print("ok")
