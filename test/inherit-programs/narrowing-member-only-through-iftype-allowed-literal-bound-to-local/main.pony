// Foo[A].f calls mk().string() in an iftype A <: Stringable val branch, where
// mk() returns A. An object literal, bound to a local, provides
// Foo[(B2 | None)] and its mk() returns None. The call is allowed in Foo, so f
// compiles for the literal. Expects None for B2 = U8, then other for
// B2 = Array[U8] val.
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
primitive Mk
  fun make2[B2: Any val](): Foo[(B2 | None)] ref =>
    let o = object ref is Foo[(B2 | None)] fun mk(): (B2 | None) => None end
    o
actor Main
  new create(env: Env) =>
    env.out.print(Mk.make2[U8]().f())
    env.out.print(Mk.make2[Array[U8] val]().f())
