// Foo.f's iftype A <: U8 branch falls through and its else returns. Bar has
// A = String, so the first branch can't run for Bar. f() is checked once, in
// Foo, where either branch can run, so the final "u8" expression is
// reachable and f() compiles. Expects "other".
trait Foo[A: Any val]
  fun f(): String =>
    iftype A <: U8 then
      None
    else
      return "other"
    end
    "u8"
class Bar is Foo[String]
actor Main
  new create(env: Env) => env.out.print(Bar.f())
