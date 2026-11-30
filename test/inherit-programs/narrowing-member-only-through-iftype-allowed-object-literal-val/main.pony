// Foo[A].f calls mk().string() in an iftype A <: Stringable val branch, where
// mk() returns A. An object literal returned as a val provides
// Foo[(B2 | None)] and its mk() returns None. The call is allowed in Foo, so f
// compiles for the literal. Expects None for B2 = U8, then other for
// B2 = Array[U8] val.
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
primitive Mk
  fun make[B2: Any val](): Foo[(B2 | None)] val =>
    object is Foo[(B2 | None)] fun mk(): (B2 | None) => None end
actor Main
  new create(env: Env) =>
    env.out.print(Mk.make[U8]().f())
    env.out.print(Mk.make[Array[U8] val]().f())
