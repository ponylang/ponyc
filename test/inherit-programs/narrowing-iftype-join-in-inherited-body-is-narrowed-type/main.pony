// Foo[A].f joins a, narrowed to U8 in the then branch, with U8(5), so x is a
// U8. Bar is Foo[String] and Show prints exact, the same as for the generic
// class Bar[String].
primitive Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U8 then "exact" else "wide" end
trait Foo[A: Any val]
  fun f(a: A): String =>
    let x = iftype A <: U8 then a else U8(5) end
    Show(x)
class Bar is Foo[String]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.f("s"))
