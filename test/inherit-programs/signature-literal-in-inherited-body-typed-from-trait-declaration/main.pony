// Foo's f() binds x to an if whose branches are mk() and the literal 1. C
// overrides mk() to return only String. In f(), mk() has Foo's type
// (U8 | String), so the literal 1 is a U8 and f() compiles. Expects 1, then
// "s" from C's mk() converted to (U8 | String).
trait Foo
  fun mk(): (U8 | String)
  fun f(c: Bool): String =>
    let x = if c then mk() else 1 end
    x.string()
class C is Foo
  new create() => None
  fun mk(): String => "s"
actor Main
  new create(env: Env) =>
    env.out.print(C.f(false))
    env.out.print(C.f(true))
