// Foo[A].f assigns iftype A <: U8 then x else 7 end to the U8 y. In the trait
// the then branch is a U8 and the literal 7 is a U8, so the assignment is
// allowed. Bar fills A with String, where the then branch can't run. Expects 8.
trait Foo[A: Any val]
  fun f(x: A): U8 =>
    let y: U8 = iftype A <: U8 then x else 7 end
    y + 1
class Bar is Foo[String]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.f("s").string())
