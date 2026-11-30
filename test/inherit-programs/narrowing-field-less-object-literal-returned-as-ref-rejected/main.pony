// make() returns an object literal with no fields and no capability, which is
// a val, where Foo[(B2 | None)] ref is declared. Expects only "function body
// isn't the result type"; the string() call in Foo's iftype branch is allowed.
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
primitive Mk
  fun make[B2: Any val](): Foo[(B2 | None)] =>
    object is Foo[(B2 | None)] fun mk(): (B2 | None) => None end
actor Main
  new create(env: Env) =>
    env.out.print(Mk.make[U8]().f())
    env.out.print(Mk.make[Array[U8] val]().f())
