// Foo[A].f returns iftype A <: U8 then x else 7 end as a U8. In the trait the
// then branch is a U8 and the literal 7 is a U8, so the body is a U8. Bar fills
// A with String, where the then branch can't run. Expects 7.
trait Foo[A: Any val]
  fun f(x: A): U8 =>
    iftype A <: U8 then x else 7 end
class Bar is Foo[String]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.f("s").string())
