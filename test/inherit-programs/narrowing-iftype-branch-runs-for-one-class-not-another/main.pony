// Bar fills A with U8 and Baz with Array[U8] val, and f()'s iftype branch
// calls mk().string(). f() is checked in Foo with A narrowed to Stringable.
// Expects "3" then "other": the branch runs for Bar and can't run for Baz.
trait Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class Bar is Foo[U8]
  fun mk(): U8 => 3
class Baz is Foo[Array[U8] val]
  fun mk(): Array[U8] val => [as U8: 1]
actor Main
  new create(env: Env) => env.out.print(Bar.f()); env.out.print(Baz.f())
