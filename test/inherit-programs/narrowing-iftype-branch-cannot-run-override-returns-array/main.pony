// Baz fills A with (Array[U8] val | None), which is not Stringable, so f()'s
// iftype branch can't run for Baz; expects "other". f() is checked in Foo with
// A narrowed to Stringable: no error, though Baz's mk() returns an Array.
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class Baz is Foo[(Array[U8] val | None)]
  new create() => None
  fun mk(): Array[U8] val => [as U8: 1]
actor Main
  new create(env: Env) => env.out.print(Baz.f())
