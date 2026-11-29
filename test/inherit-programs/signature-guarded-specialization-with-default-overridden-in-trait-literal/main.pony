// Mk.apply returns a literal of T[Q] that overrides T.f's default but not its
// specialization guarded on R <: U32. With Q = U32 the guarded body runs, and
// with Q = U8 the literal's own f does. Expects "R2 own".
trait T[R: Any val]
  fun f[X: Any val](x: X, r: R): String => "d"
  fun f[X: Any val](x: X, r: R): String iftype R <: U32 val => "R" + r.string()
trait Mk
  fun apply[Q: Any val](): T[Q] val =>
    object val is T[Q]
      fun f[X: Any val](x: X, r: Q): String => "own"
    end
primitive Make is Mk
actor Main
  new create(env: Env) =>
    env.out.print(Make[U32]().f[U8](1, 2) + " " + Make[U8]().f[U32](3, 4))
