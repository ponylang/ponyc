// Bar fills In with U8, so f()'s iftype In <: String branch, whose match on x
// has only a String case, can't run for Bar. Expects "other". f() is checked in
// Foo with In narrowed to String, so the match covers x and there is no error.
trait Foo[In: Any val]
  fun f(x: In): String =>
    iftype In <: String then
      match x | let s: String => s end
    else "other" end
class Bar is Foo[U8]
actor Main
  new create(env: Env) => env.out.print(Bar.f(1))
