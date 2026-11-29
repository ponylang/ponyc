// Foo.f mixes mk() and the literal 1 in an if. f is written in Foo, where mk
// returns (U8 | String), so the literal is a U8 even in an object literal whose
// mk returns String. Expects "1" then "s".
trait Foo
  fun mk(): (U8 | String)
  fun f(c: Bool): String =>
    let x = if c then mk() else 1 end
    x.string()
actor Main
  new create(env: Env) =>
    let o = object is Foo fun mk(): String => "s" end
    env.out.print(o.f(false))
    env.out.print(o.f(true))
