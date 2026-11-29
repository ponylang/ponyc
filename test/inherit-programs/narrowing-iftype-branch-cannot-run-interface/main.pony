// Baz provides interface Foo with A as (P | None), so f()'s iftype branch
// can't run for Baz; expects "other". f() is checked in Foo with A narrowed to
// Stringable: no error, though Baz's mk() returns a P, which has no string().
primitive P
interface Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class Baz is Foo[(P | None)]
  new create() => None
  fun mk(): P => P
actor Main
  new create(env: Env) => env.out.print(Baz.f())
