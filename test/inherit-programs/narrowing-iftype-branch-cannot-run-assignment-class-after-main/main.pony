// Baz, declared after Main, fills A with (P | None), not Stringable, so f()'s
// iftype branch assigning mk() to a Stringable local can't run for Baz. Expects
// "other" and no error: f() is checked in Foo with A narrowed to Stringable.
primitive P
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let s: Stringable val = mk()
      "s"
    else "other" end
actor Main
  new create(env: Env) =>
    let o = Baz
    env.out.print(o.f())
class Baz is Foo[(P | None)]
  new create() => None
  fun mk(): P => P
